/*
 * Copyright (c) 2026 libsoundio contributors
 *
 * This file is part of libsoundio, which is MIT licensed.
 * See http://opensource.org/licenses/MIT
 */

#include "deterministic.h"
#include "soundio_private.h"
#include "util.h"

#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* ------------------------------------------------------------------------- */
/* Sample codec (float <-> every libsoundio format). The deterministic source
 * generator speaks float; the capture recorder decodes back to float. The
 * loopback engine has its own copy of the same small codec so that the
 * example stays self contained. */

static double det_clamp_double(double v, double lo, double hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

/* Rounding helper so the backend does not need to link libm. */
static long det_lround(double x) {
    return (long)(x >= 0.0 ? x + 0.5 : x - 0.5);
}

static int32_t det_read_le24(const unsigned char *p) {
    int32_t v = (int32_t)(p[0] | (p[1] << 8) | (p[2] << 16));
    if (v & 0x800000) v |= (int32_t)0xff000000;
    return v;
}

static int32_t det_read_be24(const unsigned char *p) {
    int32_t v = (int32_t)((p[0] << 16) | (p[1] << 8) | p[2]);
    if (v & 0x800000) v |= (int32_t)0xff000000;
    return v;
}

static void det_write_le24(unsigned char *p, int32_t v) {
    p[0] = (unsigned char)(v & 0xff);
    p[1] = (unsigned char)((v >> 8) & 0xff);
    p[2] = (unsigned char)((v >> 16) & 0xff);
}

static void det_write_be24(unsigned char *p, int32_t v) {
    p[0] = (unsigned char)((v >> 16) & 0xff);
    p[1] = (unsigned char)((v >> 8) & 0xff);
    p[2] = (unsigned char)(v & 0xff);
}

static double det_decode_sample(const char *ptr, enum SoundIoFormat format) {
    const unsigned char *p = (const unsigned char *)ptr;
    switch (format) {
    case SoundIoFormatS8:      return (double)(int8_t)p[0] / 128.0;
    case SoundIoFormatU8:      return ((double)p[0] - 128.0) / 128.0;
    case SoundIoFormatS16LE:    return (double)(int16_t)(p[0] | (p[1] << 8)) / 32768.0;
    case SoundIoFormatS16BE:    return (double)(int16_t)((p[0] << 8) | p[1]) / 32768.0;
    case SoundIoFormatU16LE:    return ((double)(uint16_t)(p[0] | (p[1] << 8)) - 32768.0) / 32768.0;
    case SoundIoFormatU16BE:    return ((double)(uint16_t)((p[0] << 8) | p[1]) - 32768.0) / 32768.0;
    case SoundIoFormatS24LE:    return (double)det_read_le24(p) / 8388608.0;
    case SoundIoFormatS24BE:    return (double)det_read_be24(p + 1) / 8388608.0;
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

static void det_encode_sample(char *ptr, enum SoundIoFormat format, double value) {
    unsigned char *p = (unsigned char *)ptr;
    value = det_clamp_double(value, -1.0, 1.0);
    switch (format) {
    case SoundIoFormatS8:
        p[0] = (unsigned char)((int)det_lround(value * 127.0));
        break;
    case SoundIoFormatU8:
        p[0] = (unsigned char)((int)det_lround(value * 127.0 + 128.0));
        break;
    case SoundIoFormatS16LE: {
        int16_t v = (int16_t)det_lround(value * 32767.0);
        p[0] = (unsigned char)(v & 0xff); p[1] = (unsigned char)((v >> 8) & 0xff);
        break;
    }
    case SoundIoFormatS16BE: {
        int16_t v = (int16_t)det_lround(value * 32767.0);
        p[0] = (unsigned char)((v >> 8) & 0xff); p[1] = (unsigned char)(v & 0xff);
        break;
    }
    case SoundIoFormatU16LE: {
        uint16_t v = (uint16_t)det_lround(value * 32767.0 + 32768.0);
        p[0] = (unsigned char)(v & 0xff); p[1] = (unsigned char)((v >> 8) & 0xff);
        break;
    }
    case SoundIoFormatU16BE: {
        uint16_t v = (uint16_t)det_lround(value * 32767.0 + 32768.0);
        p[0] = (unsigned char)((v >> 8) & 0xff); p[1] = (unsigned char)(v & 0xff);
        break;
    }
    case SoundIoFormatS24LE:
        det_write_le24(p, (int32_t)det_lround(value * 8388607.0));
        p[3] = 0;
        break;
    case SoundIoFormatS24BE:
        det_write_be24(p + 1, (int32_t)det_lround(value * 8388607.0));
        p[0] = 0;
        break;
    case SoundIoFormatU24LE: {
        int32_t v = (int32_t)det_lround(value * 8388607.0 + 8388608.0);
        det_write_le24(p, v); p[3] = 0;
        break;
    }
    case SoundIoFormatU24BE: {
        int32_t v = (int32_t)det_lround(value * 8388607.0 + 8388608.0);
        det_write_be24(p + 1, v); p[0] = 0;
        break;
    }
    case SoundIoFormatS32LE: {
        int32_t v = (int32_t)det_lround(value * 2147483647.0);
        p[0] = (unsigned char)(v & 0xff); p[1] = (unsigned char)((v >> 8) & 0xff);
        p[2] = (unsigned char)((v >> 16) & 0xff); p[3] = (unsigned char)((v >> 24) & 0xff);
        break;
    }
    case SoundIoFormatS32BE: {
        int32_t v = (int32_t)det_lround(value * 2147483647.0);
        p[0] = (unsigned char)((v >> 24) & 0xff); p[1] = (unsigned char)((v >> 16) & 0xff);
        p[2] = (unsigned char)((v >> 8) & 0xff); p[3] = (unsigned char)(v & 0xff);
        break;
    }
    case SoundIoFormatU32LE: {
        uint32_t v = (uint32_t)det_lround(value * 2147483647.0 + 2147483648.0);
        p[0] = (unsigned char)(v & 0xff); p[1] = (unsigned char)((v >> 8) & 0xff);
        p[2] = (unsigned char)((v >> 16) & 0xff); p[3] = (unsigned char)((v >> 24) & 0xff);
        break;
    }
    case SoundIoFormatU32BE: {
        uint32_t v = (uint32_t)det_lround(value * 2147483647.0 + 2147483648.0);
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
/* Deterministic ring: plain fixed byte storage with monotonic offsets and    */
/* modulo wrapping. Access is single-threaded (the test drives every tick).   */

static int det_ring_init(struct SoundIoDetRing *ring, int capacity_bytes) {
    ring->storage = (char *)calloc(1, (size_t)capacity_bytes);
    if (!ring->storage)
        return SoundIoErrorNoMem;
    ring->capacity_bytes = capacity_bytes;
    ring->write_offset = 0;
    ring->read_offset = 0;
    return 0;
}

static void det_ring_deinit(struct SoundIoDetRing *ring) {
    free(ring->storage);
    ring->storage = NULL;
    ring->capacity_bytes = 0;
}

static int det_ring_fill_bytes(const struct SoundIoDetRing *ring) {
    return (int)(ring->write_offset - ring->read_offset);
}

static int det_clock_advance(struct SoundIoDetClock *clock) {
    clock->accumulator += (long long)clock->period_frames * (1000000LL + clock->drift_ppm);
    long long emitted = clock->accumulator / 1000000LL;
    clock->accumulator %= 1000000LL;
    clock->total_frames += emitted;
    return (int)emitted;
}

static void det_clock_reset(struct SoundIoDetClock *clock) {
    clock->accumulator = 0;
}

/* ------------------------------------------------------------------------- */
/* Backend device setup (mirrors the dummy backend's device list).           */

static void set_all_device_formats(struct SoundIoDevice *device) {
    device->format_count = 18;
    device->formats = ALLOCATE(enum SoundIoFormat, device->format_count);
    if (!device->formats)
        return;
    device->formats[0] = SoundIoFormatFloat32NE;
    device->formats[1] = SoundIoFormatFloat32FE;
    device->formats[2] = SoundIoFormatS32NE;
    device->formats[3] = SoundIoFormatS32FE;
    device->formats[4] = SoundIoFormatU32NE;
    device->formats[5] = SoundIoFormatU32FE;
    device->formats[6] = SoundIoFormatS24NE;
    device->formats[7] = SoundIoFormatS24FE;
    device->formats[8] = SoundIoFormatU24NE;
    device->formats[9] = SoundIoFormatU24FE;
    device->formats[10] = SoundIoFormatS16NE;
    device->formats[11] = SoundIoFormatS16FE;
    device->formats[12] = SoundIoFormatU16NE;
    device->formats[13] = SoundIoFormatU16FE;
    device->formats[14] = SoundIoFormatS8;
    device->formats[15] = SoundIoFormatU8;
    device->formats[16] = SoundIoFormatFloat64NE;
    device->formats[17] = SoundIoFormatFloat64FE;
}

static void set_all_device_sample_rates(struct SoundIoDevice *device) {
    struct SoundIoDevicePrivate *dev = (struct SoundIoDevicePrivate *)device;
    device->sample_rate_count = 1;
    device->sample_rates = &dev->prealloc_sample_rate_range;
    device->sample_rates[0].min = SOUNDIO_MIN_SAMPLE_RATE;
    device->sample_rates[0].max = SOUNDIO_MAX_SAMPLE_RATE;
}

static void set_all_device_channel_layouts(struct SoundIoDevice *device) {
    device->layout_count = soundio_channel_layout_builtin_count();
    device->layouts = ALLOCATE(struct SoundIoChannelLayout, device->layout_count);
    if (!device->layouts)
        return;
    for (int i = 0; i < device->layout_count; i += 1)
        device->layouts[i] = *soundio_channel_layout_get_builtin(i);
}

static int det_make_device(struct SoundIoPrivate *si, enum SoundIoDeviceAim aim,
        const char *id, const char *name) {
    struct SoundIoDevicePrivate *dev = ALLOCATE(struct SoundIoDevicePrivate, 1);
    if (!dev)
        return SoundIoErrorNoMem;
    struct SoundIoDevice *device = &dev->pub;

    device->ref_count = 1;
    device->soundio = &si->pub;
    device->id = strdup(id);
    device->name = strdup(name);
    if (!device->id || !device->name) {
        soundio_device_unref(device);
        return SoundIoErrorNoMem;
    }

    set_all_device_channel_layouts(device);
    set_all_device_formats(device);
    set_all_device_sample_rates(device);

    device->software_latency_current = 0.1;
    device->software_latency_min = 0.01;
    device->software_latency_max = 4.0;
    device->sample_rate_current = 48000;
    device->aim = aim;

    int append_err;
    if (aim == SoundIoDeviceAimOutput)
        append_err = SoundIoListDevicePtr_append(&si->safe_devices_info->output_devices, device);
    else
        append_err = SoundIoListDevicePtr_append(&si->safe_devices_info->input_devices, device);
    if (append_err) {
        soundio_device_unref(device);
        return SoundIoErrorNoMem;
    }
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Backend vtable                                                            */

static void destroy_deterministic(struct SoundIoPrivate *si) {
    struct SoundIoDeterministic *sid = &si->backend_data.deterministic;
    if (sid->cond)
        soundio_os_cond_destroy(sid->cond);
    if (sid->mutex)
        soundio_os_mutex_destroy(sid->mutex);
}

static void flush_events_deterministic(struct SoundIoPrivate *si) {
    struct SoundIoDeterministic *sid = &si->backend_data.deterministic;
    if (sid->devices_emitted)
        return;
    sid->devices_emitted = true;
    si->pub.on_devices_change(&si->pub);
}

static void wait_events_deterministic(struct SoundIoPrivate *si) {
    struct SoundIoDeterministic *sid = &si->backend_data.deterministic;
    flush_events_deterministic(si);
    soundio_os_cond_wait(sid->cond, NULL);
}

static void wakeup_deterministic(struct SoundIoPrivate *si) {
    struct SoundIoDeterministic *sid = &si->backend_data.deterministic;
    soundio_os_cond_signal(sid->cond, NULL);
}

static void force_device_scan_deterministic(struct SoundIoPrivate *si) {
    (void)si;
}

static int outstream_open_deterministic(struct SoundIoPrivate *si,
        struct SoundIoOutStreamPrivate *os) {
    struct SoundIoOutStream *outstream = &os->pub;
    struct SoundIoOutStreamDeterministic *osd = &os->backend_data.deterministic;
    struct SoundIoDeterministic *sid = &si->backend_data.deterministic;
    struct SoundIoDeterministicConfig *cfg = &sid->config;

    SOUNDIO_ATOMIC_STORE(osd->pause_requested, false);
    osd->det = sid;
    osd->primed = false;
    osd->frames_left = 0;
    osd->write_frame_count = 0;

    int rate = cfg->sample_rate > 0 ? cfg->sample_rate : outstream->sample_rate;
    int period = cfg->period_frames > 0 ? cfg->period_frames : rate / 100;
    int ring_frames = cfg->out_ring_frames > 0 ? cfg->out_ring_frames : rate / 5;

    osd->clock.nominal_rate = rate;
    osd->clock.drift_ppm = cfg->out_drift_ppm;
    osd->clock.period_frames = period;
    osd->clock.accumulator = 0;
    osd->clock.total_frames = 0;

    int err = det_ring_init(&osd->ring, outstream->bytes_per_frame * ring_frames);
    if (err)
        return err;

    if (outstream->software_latency == 0.0)
        outstream->software_latency = (double)ring_frames / (double)rate;

    return 0;
}

static void outstream_destroy_deterministic(struct SoundIoPrivate *si,
        struct SoundIoOutStreamPrivate *os) {
    (void)si;
    struct SoundIoOutStreamDeterministic *osd = &os->backend_data.deterministic;
    det_ring_deinit(&osd->ring);
}

static int outstream_start_deterministic(struct SoundIoPrivate *si,
        struct SoundIoOutStreamPrivate *os) {
    (void)si; (void)os;
    /* No thread: the test harness drives the clock and callbacks. */
    return 0;
}

static int outstream_pause_deterministic(struct SoundIoPrivate *si,
        struct SoundIoOutStreamPrivate *os, bool pause) {
    (void)si;
    struct SoundIoOutStreamDeterministic *osd = &os->backend_data.deterministic;
    SOUNDIO_ATOMIC_STORE(osd->pause_requested, pause);
    return 0;
}

static int outstream_clear_buffer_deterministic(struct SoundIoPrivate *si,
        struct SoundIoOutStreamPrivate *os) {
    (void)si;
    struct SoundIoOutStreamDeterministic *osd = &os->backend_data.deterministic;
    osd->ring.write_offset = 0;
    osd->ring.read_offset = 0;
    osd->frames_left = 0;
    osd->primed = false;
    return 0;
}

static int outstream_get_latency_deterministic(struct SoundIoPrivate *si,
        struct SoundIoOutStreamPrivate *os, double *out_latency) {
    (void)si;
    struct SoundIoOutStream *outstream = &os->pub;
    struct SoundIoOutStreamDeterministic *osd = &os->backend_data.deterministic;
    int fill_frames = det_ring_fill_bytes(&osd->ring) / outstream->bytes_per_frame;
    *out_latency = (double)fill_frames / (double)outstream->sample_rate;
    return 0;
}

static int outstream_begin_write_deterministic(struct SoundIoPrivate *si,
        struct SoundIoOutStreamPrivate *os, struct SoundIoChannelArea **out_areas,
        int *frame_count) {
    (void)si;
    struct SoundIoOutStream *outstream = &os->pub;
    struct SoundIoOutStreamDeterministic *osd = &os->backend_data.deterministic;

    if (*frame_count <= 0)
        return SoundIoErrorInvalid;
    if (*frame_count > osd->frames_left)
        return SoundIoErrorInvalid;

    int bpf = outstream->bytes_per_frame;
    int bps = outstream->bytes_per_sample;
    unsigned long wo = osd->ring.write_offset;
    int offset_in_ring = (int)(wo % (unsigned long)osd->ring.capacity_bytes);
    int contig_frames = (osd->ring.capacity_bytes - offset_in_ring) / bpf;

    int fc = *frame_count;
    int seg_max = osd->det->config.out_segment_max;
    if (seg_max > 0 && fc > seg_max)
        fc = seg_max;
    if (fc > contig_frames)
        fc = contig_frames;
    if (fc <= 0)
        return SoundIoErrorInvalid;

    char *write_ptr = osd->ring.storage + offset_in_ring;
    for (int ch = 0; ch < outstream->layout.channel_count; ch += 1) {
        osd->areas[ch].ptr = write_ptr + bps * ch;
        osd->areas[ch].step = bpf;
    }

    osd->write_frame_count = fc;
    *frame_count = fc;
    *out_areas = osd->areas;
    return 0;
}

static int outstream_end_write_deterministic(struct SoundIoPrivate *si,
        struct SoundIoOutStreamPrivate *os) {
    (void)si;
    struct SoundIoOutStream *outstream = &os->pub;
    struct SoundIoOutStreamDeterministic *osd = &os->backend_data.deterministic;
    int byte_count = osd->write_frame_count * outstream->bytes_per_frame;
    osd->ring.write_offset += (unsigned long)byte_count;
    osd->frames_left -= osd->write_frame_count;
    osd->det->config.write_frames += osd->write_frame_count;
    osd->det->config.write_segments += 1;
    return 0;
}

static int instream_open_deterministic(struct SoundIoPrivate *si,
        struct SoundIoInStreamPrivate *is) {
    struct SoundIoInStream *instream = &is->pub;
    struct SoundIoInStreamDeterministic *isd = &is->backend_data.deterministic;
    struct SoundIoDeterministic *sid = &si->backend_data.deterministic;
    struct SoundIoDeterministicConfig *cfg = &sid->config;

    SOUNDIO_ATOMIC_STORE(isd->pause_requested, false);
    isd->det = sid;
    isd->frames_left = 0;
    isd->read_frame_count = 0;

    int rate = cfg->sample_rate > 0 ? cfg->sample_rate : instream->sample_rate;
    int period = cfg->period_frames > 0 ? cfg->period_frames : rate / 100;
    int ring_frames = cfg->in_ring_frames > 0 ? cfg->in_ring_frames : rate * 2 / 5;

    isd->clock.nominal_rate = rate;
    isd->clock.drift_ppm = cfg->in_drift_ppm;
    isd->clock.period_frames = period;
    isd->clock.accumulator = 0;
    isd->clock.total_frames = 0;

    int err = det_ring_init(&isd->ring, instream->bytes_per_frame * ring_frames);
    if (err)
        return err;

    if (instream->software_latency == 0.0)
        instream->software_latency = (double)ring_frames / (double)rate;

    return 0;
}

static void instream_destroy_deterministic(struct SoundIoPrivate *si,
        struct SoundIoInStreamPrivate *is) {
    (void)si;
    struct SoundIoInStreamDeterministic *isd = &is->backend_data.deterministic;
    det_ring_deinit(&isd->ring);
}

static int instream_start_deterministic(struct SoundIoPrivate *si,
        struct SoundIoInStreamPrivate *is) {
    (void)si; (void)is;
    return 0;
}

static int instream_pause_deterministic(struct SoundIoPrivate *si,
        struct SoundIoInStreamPrivate *is, bool pause) {
    (void)si;
    struct SoundIoInStreamDeterministic *isd = &is->backend_data.deterministic;
    SOUNDIO_ATOMIC_STORE(isd->pause_requested, pause);
    return 0;
}

static int instream_get_latency_deterministic(struct SoundIoPrivate *si,
        struct SoundIoInStreamPrivate *is, double *out_latency) {
    (void)si;
    struct SoundIoInStream *instream = &is->pub;
    struct SoundIoInStreamDeterministic *isd = &is->backend_data.deterministic;
    int fill_frames = det_ring_fill_bytes(&isd->ring) / instream->bytes_per_frame;
    *out_latency = (double)fill_frames / (double)instream->sample_rate;
    return 0;
}

static int instream_begin_read_deterministic(struct SoundIoPrivate *si,
        struct SoundIoInStreamPrivate *is, struct SoundIoChannelArea **out_areas,
        int *frame_count) {
    (void)si;
    struct SoundIoInStream *instream = &is->pub;
    struct SoundIoInStreamDeterministic *isd = &is->backend_data.deterministic;

    if (*frame_count <= 0)
        return SoundIoErrorInvalid;
    if (*frame_count > isd->frames_left)
        return SoundIoErrorInvalid;

    int bpf = instream->bytes_per_frame;
    int bps = instream->bytes_per_sample;
    unsigned long ro = isd->ring.read_offset;
    int offset_in_ring = (int)(ro % (unsigned long)isd->ring.capacity_bytes);
    int contig_frames = (isd->ring.capacity_bytes - offset_in_ring) / bpf;

    int fc = *frame_count;
    int seg_max = isd->det->config.in_segment_max;
    if (seg_max > 0 && fc > seg_max)
        fc = seg_max;
    if (fc > contig_frames)
        fc = contig_frames;
    if (fc <= 0)
        return SoundIoErrorInvalid;

    char *read_ptr = isd->ring.storage + offset_in_ring;
    for (int ch = 0; ch < instream->layout.channel_count; ch += 1) {
        isd->areas[ch].ptr = read_ptr + bps * ch;
        isd->areas[ch].step = bpf;
    }

    isd->read_frame_count = fc;
    *frame_count = fc;
    *out_areas = isd->areas;
    return 0;
}

static int instream_end_read_deterministic(struct SoundIoPrivate *si,
        struct SoundIoInStreamPrivate *is) {
    (void)si;
    struct SoundIoInStream *instream = &is->pub;
    struct SoundIoInStreamDeterministic *isd = &is->backend_data.deterministic;
    int byte_count = isd->read_frame_count * instream->bytes_per_frame;
    isd->ring.read_offset += (unsigned long)byte_count;
    isd->frames_left -= isd->read_frame_count;
    isd->det->config.read_frames += isd->read_frame_count;
    isd->det->config.read_segments += 1;
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Test driven ticks                                                         */

int soundio_deterministic_prime_output(struct SoundIoOutStream *outstream) {
    struct SoundIoOutStreamPrivate *os = (struct SoundIoOutStreamPrivate *)outstream;
    struct SoundIoOutStreamDeterministic *osd = &os->backend_data.deterministic;
    if (osd->primed)
        return 0;
    int ring_frames = osd->ring.capacity_bytes / outstream->bytes_per_frame;
    osd->frames_left = ring_frames;
    outstream->write_callback(outstream, 0, ring_frames);
    osd->primed = true;
    return 0;
}

int soundio_deterministic_tick_input(struct SoundIoInStream *instream) {
    struct SoundIoInStreamPrivate *is = (struct SoundIoInStreamPrivate *)instream;
    struct SoundIoInStreamDeterministic *isd = &is->backend_data.deterministic;
    struct SoundIoDeterministicConfig *cfg = &isd->det->config;

    if (SOUNDIO_ATOMIC_LOAD(isd->pause_requested))
        return 0;

    int emitted = det_clock_advance(&isd->clock);
    cfg->in_clock_frames += emitted;

    int bpf = instream->bytes_per_frame;
    int ch_count = instream->layout.channel_count;
    int fill_bytes = det_ring_fill_bytes(&isd->ring);
    int free_frames = (isd->ring.capacity_bytes - fill_bytes) / bpf;
    int write_count = emitted < free_frames ? emitted : free_frames;
    if (write_count < emitted)
        cfg->input_overflows += emitted - write_count;

    long first_index = isd->clock.total_frames - emitted;
    float frame_samples[SOUNDIO_MAX_CHANNELS];
    for (int i = 0; i < write_count; i += 1) {
        memset(frame_samples, 0, sizeof(frame_samples));
        if (cfg->generate)
            cfg->generate(cfg->generate_userdata, first_index + i, ch_count, frame_samples);

        unsigned long coord = isd->ring.write_offset + (unsigned long)i * (unsigned long)bpf;
        char *dst = isd->ring.storage + (int)(coord % (unsigned long)isd->ring.capacity_bytes);
        for (int ch = 0; ch < ch_count; ch += 1)
            det_encode_sample(dst + ch * instream->bytes_per_sample,
                    instream->format, (double)frame_samples[ch]);
    }
    isd->ring.write_offset += (unsigned long)write_count * (unsigned long)bpf;

    int fill_frames = det_ring_fill_bytes(&isd->ring) / bpf;
    isd->frames_left = fill_frames;
    if (fill_frames > 0 && instream->read_callback)
        instream->read_callback(instream, 0, fill_frames);

    return emitted;
}

int soundio_deterministic_tick_output(struct SoundIoOutStream *outstream) {
    struct SoundIoOutStreamPrivate *os = (struct SoundIoOutStreamPrivate *)outstream;
    struct SoundIoOutStreamDeterministic *osd = &os->backend_data.deterministic;
    struct SoundIoDeterministicConfig *cfg = &osd->det->config;

    if (SOUNDIO_ATOMIC_LOAD(osd->pause_requested))
        return 0;

    if (!osd->primed)
        soundio_deterministic_prime_output(outstream);

    int emitted = det_clock_advance(&osd->clock);
    cfg->out_clock_frames += emitted;

    int bpf = outstream->bytes_per_frame;
    int bps = outstream->bytes_per_sample;
    int ch_count = outstream->layout.channel_count;

    int fill_frames = det_ring_fill_bytes(&osd->ring) / bpf;
    int play_count = emitted < fill_frames ? emitted : fill_frames;

    for (int i = 0; i < play_count; i += 1) {
        unsigned long coord = osd->ring.read_offset + (unsigned long)i * (unsigned long)bpf;
        const char *src = osd->ring.storage + (int)(coord % (unsigned long)osd->ring.capacity_bytes);
        if (cfg->capture && cfg->captured_frames < cfg->capture_capacity_frames) {
            for (int ch = 0; ch < ch_count; ch += 1) {
                double v = det_decode_sample(src + ch * bps, outstream->format);
                cfg->capture[(size_t)cfg->captured_frames * ch_count + ch] = (float)v;
            }
            cfg->captured_frames += 1;
        }
    }
    osd->ring.read_offset += (unsigned long)play_count * (unsigned long)bpf;

    if (play_count < emitted) {
        cfg->output_underruns += 1;
        if (outstream->underflow_callback)
            outstream->underflow_callback(outstream);
        int missing = emitted - play_count;
        for (int i = 0; i < missing; i += 1) {
            if (cfg->capture && cfg->captured_frames < cfg->capture_capacity_frames) {
                for (int ch = 0; ch < ch_count; ch += 1)
                    cfg->capture[(size_t)cfg->captured_frames * ch_count + ch] = 0.0f;
                cfg->captured_frames += 1;
            }
        }
    }

    int free_frames = (osd->ring.capacity_bytes - det_ring_fill_bytes(&osd->ring)) / bpf;
    osd->frames_left = free_frames;
    if (free_frames > 0 && outstream->write_callback)
        outstream->write_callback(outstream, 0, free_frames);

    return emitted;
}

void soundio_deterministic_reset_input(struct SoundIoInStream *instream) {
    struct SoundIoInStreamPrivate *is = (struct SoundIoInStreamPrivate *)instream;
    struct SoundIoInStreamDeterministic *isd = &is->backend_data.deterministic;
    isd->ring.write_offset = 0;
    isd->ring.read_offset = 0;
    isd->frames_left = 0;
    det_clock_reset(&isd->clock);
}

void soundio_deterministic_reset_output(struct SoundIoOutStream *outstream) {
    struct SoundIoOutStreamPrivate *os = (struct SoundIoOutStreamPrivate *)outstream;
    struct SoundIoOutStreamDeterministic *osd = &os->backend_data.deterministic;
    osd->ring.write_offset = 0;
    osd->ring.read_offset = 0;
    osd->frames_left = 0;
    osd->primed = false;
    det_clock_reset(&osd->clock);
}

/* ------------------------------------------------------------------------- */
/* Backend registration                                                      */

int soundio_deterministic_init(struct SoundIoPrivate *si) {
    struct SoundIoDeterministic *sid = &si->backend_data.deterministic;

    memset(sid, 0, sizeof(*sid));
    sid->config.sample_rate = 48000;
    sid->config.period_frames = 480;
    sid->config.in_ring_frames = 4096;
    sid->config.out_ring_frames = 512;

    sid->mutex = soundio_os_mutex_create();
    if (!sid->mutex) {
        destroy_deterministic(si);
        return SoundIoErrorNoMem;
    }
    sid->cond = soundio_os_cond_create();
    if (!sid->cond) {
        destroy_deterministic(si);
        return SoundIoErrorNoMem;
    }

    assert(!si->safe_devices_info);
    si->safe_devices_info = ALLOCATE(struct SoundIoDevicesInfo, 1);
    if (!si->safe_devices_info) {
        destroy_deterministic(si);
        return SoundIoErrorNoMem;
    }
    si->safe_devices_info->default_input_index = 0;
    si->safe_devices_info->default_output_index = 0;

    int err;
    if ((err = det_make_device(si, SoundIoDeviceAimOutput, "deterministic-out",
            "Deterministic Output Device")))
        return err;
    if ((err = det_make_device(si, SoundIoDeviceAimInput, "deterministic-in",
            "Deterministic Input Device")))
        return err;

    si->destroy = destroy_deterministic;
    si->flush_events = flush_events_deterministic;
    si->wait_events = wait_events_deterministic;
    si->wakeup = wakeup_deterministic;
    si->force_device_scan = force_device_scan_deterministic;

    si->outstream_open = outstream_open_deterministic;
    si->outstream_destroy = outstream_destroy_deterministic;
    si->outstream_start = outstream_start_deterministic;
    si->outstream_begin_write = outstream_begin_write_deterministic;
    si->outstream_end_write = outstream_end_write_deterministic;
    si->outstream_clear_buffer = outstream_clear_buffer_deterministic;
    si->outstream_pause = outstream_pause_deterministic;
    si->outstream_get_latency = outstream_get_latency_deterministic;

    si->instream_open = instream_open_deterministic;
    si->instream_destroy = instream_destroy_deterministic;
    si->instream_start = instream_start_deterministic;
    si->instream_begin_read = instream_begin_read_deterministic;
    si->instream_end_read = instream_end_read_deterministic;
    si->instream_pause = instream_pause_deterministic;
    si->instream_get_latency = instream_get_latency_deterministic;

    return 0;
}

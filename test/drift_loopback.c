/*
 * test/drift_loopback.c
 *
 * Deterministic verification for the optional drift compensation in the
 * sio_microphone loopback example (example/sio_loopback.c).
 *
 * The test connects the REAL loopback engine and the REAL SoundIo stream
 * callbacks to the sound-card-free deterministic backend
 * (src/deterministic.c). Both virtual device clocks advance with exact
 * integer/rational period steps and can be configured with signed ppm drift,
 * segmented begin/end sizes and a one-shot pause.
 *
 * Coverage:
 *   - zero drift + weird segment sizes: exact known L/R sine prefix through
 *     the whole begin/end segmentation and prefill pipeline;
 *   - positive and negative drift: depth stays near the configured target,
 *     the estimator converges to the clock ratio, the slow L/R sines keep
 *     their known frequencies and channel mapping;
 *   - one pause/resume: reset/re-prefill/estimator reset, no stale PCM,
 *     counts still reconcile;
 *   - controller clamp and slew-rate configuration;
 *   - output underflow zero-fill at the engine core;
 *   - a long-run comparison showing the deviation of an always-1:1 /
 *     enlarge-ring-only implementation versus the compensated loop.
 */

#undef NDEBUG

#include "soundio_private.h"
#include "deterministic.h"
#include "sio_loopback.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdarg.h>
#include <limits.h>

#ifndef DTEST_PI
#define DTEST_PI 3.14159265358979323846
#endif

static int g_failures = 0;
static int g_checks = 0;

static void check(int condition, const char *fmt, ...) {
    g_checks += 1;
    if (condition) {
        printf("  ok - ");
    } else {
        g_failures += 1;
        printf("  FAIL - ");
    }
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
}

/* ------------------------------------------------------------------------- */
/* Known two-channel slow sine source, with a log of every generated frame.   */

struct SineSource {
    double freq_l;
    double freq_r;
    double phase_r;
    double amplitude;
    int rate;
    float *log;
    long log_capacity;
    long logged;
};

static void sine_generate(void *userdata, long frame_index, int channel_count,
        float *interleaved) {
    struct SineSource *src = (struct SineSource *)userdata;
    (void)channel_count;
    double phase_l = 2.0 * DTEST_PI * src->freq_l * (double)frame_index /
        (double)src->rate;
    double phase_r = 2.0 * DTEST_PI * src->freq_r * (double)frame_index /
        (double)src->rate + src->phase_r;
    float l = (float)(src->amplitude * sin(phase_l));
    float r = (float)(src->amplitude * sin(phase_r));
    interleaved[0] = l;
    interleaved[1] = r;
    if (src->log && src->logged < src->log_capacity) {
        src->log[(size_t)src->logged * 2 + 0] = l;
        src->log[(size_t)src->logged * 2 + 1] = r;
        src->logged += 1;
    }
}

/* ------------------------------------------------------------------------- */
/* Scenario definition and runner                                             */

struct DriftParams {
    const char *label;
    int rate;
    int in_ppm;
    int out_ppm;
    int period_frames;
    int in_segment_max;
    int out_segment_max;
    int in_ring_frames;
    int out_ring_frames;
    int target_frames;
    int engine_cap_frames;
    int prefill_frames;       /* 0 -> target */
    int max_ppm;
    double slew_ppm_per_second;
    double freq_l;
    double freq_r;
    double amplitude;

    /* Simulation schedule (seconds of nominal audio). */
    int total_seconds;        /* used when pause_seconds < 0 */
    double pause_at_seconds;  /* < 0 disables the pause */
    int pause_ticks;          /* idle virtual periods while paused */
    int post_seconds;         /* active seconds after the pause */

    /* Assertion tuning. */
    int settle_seconds;
    int depth_band;           /* 0 disables depth band check */
    long max_zero_frames;
    int check_waveform;       /* frequency / mapping checks */
    int exact_identity;       /* exact prefix vs source log */
};

struct DriftResult {
    int setup_ok;
    long active_ticks;
    long in_clock_frames;
    long out_clock_frames;
    long captured_frames;
    long source_frames;
    long det_read_frames;
    long det_write_frames;
    long det_read_segments;
    long det_write_segments;
    long det_underruns;
    long det_overflows;
    long capture_at_resume;
    long prime_frames;
    int pause_ran;

    struct SioLoopbackStats lb;
    int depth_min_after_settle;
    int depth_max_after_settle;
    int depth_min_all;
    int depth_max_all;
    int corr_min_after_settle;
    int corr_max_after_settle;

    float *capture;
    long capture_capacity;
    float *source_log;
    long source_capacity;
    struct SoundIo *soundio;
    struct SoundIoInStream *instream;
    struct SoundIoOutStream *outstream;
    struct SioLoopback *engine;
    struct SineSource source;
};

static void result_free(struct DriftResult *r) {
    if (r->engine)
        sio_loopback_destroy(r->engine);
    if (r->outstream)
        soundio_outstream_destroy(r->outstream);
    if (r->instream)
        soundio_instream_destroy(r->instream);
    if (r->soundio)
        soundio_destroy(r->soundio);
    free(r->capture);
    free(r->source_log);
    memset(r, 0, sizeof(*r));
}

static int run_scenario(const struct DriftParams *p, struct DriftResult *r) {
    memset(r, 0, sizeof(*r));
    r->depth_min_after_settle = INT_MAX;
    r->depth_max_after_settle = INT_MIN;
    r->depth_min_all = INT_MAX;
    r->depth_max_all = INT_MIN;
    r->corr_min_after_settle = INT_MAX;
    r->corr_max_after_settle = INT_MIN;

    int rate = p->rate > 0 ? p->rate : 48000;
    int period = p->period_frames > 0 ? p->period_frames : rate / 100;
    int ticks_per_second = rate / period;

    int pre_ticks;
    int post_ticks = 0;
    if (p->pause_at_seconds >= 0.0) {
        pre_ticks = (int)(p->pause_at_seconds * (double)ticks_per_second);
        post_ticks = p->post_seconds * ticks_per_second;
    } else {
        pre_ticks = p->total_seconds * ticks_per_second;
    }
    r->active_ticks = (long)pre_ticks + post_ticks;

    long max_clock = (long)r->active_ticks * period +
        (long)r->active_ticks * period *
            (long)(abs(p->in_ppm) > abs(p->out_ppm) ? abs(p->in_ppm) : abs(p->out_ppm)) /
            1000000L +
        r->active_ticks + 8192;
    r->capture_capacity = max_clock;
    r->source_capacity = max_clock;
    r->capture = (float *)calloc((size_t)max_clock * 2, sizeof(float));
    r->source_log = (float *)calloc((size_t)max_clock * 2, sizeof(float));
    if (!r->capture || !r->source_log) {
        printf("  FAIL - %s: out of memory for buffers\n", p->label);
        result_free(r);
        return 0;
    }

    r->source.freq_l = p->freq_l > 0.0 ? p->freq_l : 3.0;
    r->source.freq_r = p->freq_r > 0.0 ? p->freq_r : 5.0;
    r->source.phase_r = 0.7;
    r->source.amplitude = p->amplitude > 0.0 ? p->amplitude : 0.5;
    r->source.rate = rate;
    r->source.log = r->source_log;
    r->source.log_capacity = max_clock;

    r->soundio = soundio_create();
    if (!r->soundio) {
        printf("  FAIL - %s: soundio_create\n", p->label);
        result_free(r);
        return 0;
    }
    int err = soundio_connect_backend(r->soundio, SoundIoBackendDeterministic);
    if (err) {
        printf("  FAIL - %s: connect deterministic: %s\n", p->label,
                soundio_strerror(err));
        result_free(r);
        return 0;
    }

    struct SoundIoPrivate *si = (struct SoundIoPrivate *)r->soundio;
    struct SoundIoDeterministicConfig *cfg =
        &si->backend_data.deterministic.config;
    cfg->sample_rate = rate;
    cfg->in_drift_ppm = p->in_ppm;
    cfg->out_drift_ppm = p->out_ppm;
    cfg->period_frames = period;
    cfg->in_segment_max = p->in_segment_max;
    cfg->out_segment_max = p->out_segment_max;
    cfg->in_ring_frames = p->in_ring_frames > 0 ? p->in_ring_frames : 4096;
    cfg->out_ring_frames = p->out_ring_frames > 0 ? p->out_ring_frames : 512;
    cfg->generate = sine_generate;
    cfg->generate_userdata = &r->source;
    cfg->capture = r->capture;
    cfg->capture_capacity_frames = (int)max_clock;

    soundio_flush_events(r->soundio);

    int out_idx = soundio_default_output_device_index(r->soundio);
    int in_idx = soundio_default_input_device_index(r->soundio);
    if (out_idx < 0 || in_idx < 0) {
        printf("  FAIL - %s: no deterministic devices\n", p->label);
        result_free(r);
        return 0;
    }
    struct SoundIoDevice *out_device = soundio_get_output_device(r->soundio, out_idx);
    struct SoundIoDevice *in_device = soundio_get_input_device(r->soundio, in_idx);
    const struct SoundIoChannelLayout *stereo = soundio_channel_layout_get_default(2);
    if (!out_device || !in_device || !stereo) {
        printf("  FAIL - %s: device/layout lookup\n", p->label);
        result_free(r);
        return 0;
    }

    r->instream = soundio_instream_create(in_device);
    r->outstream = soundio_outstream_create(out_device);
    if (!r->instream || !r->outstream) {
        printf("  FAIL - %s: stream create\n", p->label);
        result_free(r);
        return 0;
    }
    r->instream->format = SoundIoFormatFloat32NE;
    r->instream->sample_rate = rate;
    r->instream->layout = *stereo;
    r->instream->software_latency = 0.1;
    r->instream->read_callback = sio_loopback_read_callback;

    r->outstream->format = SoundIoFormatFloat32NE;
    r->outstream->sample_rate = rate;
    r->outstream->layout = *stereo;
    r->outstream->software_latency = 0.1;
    r->outstream->write_callback = sio_loopback_write_callback;
    r->outstream->underflow_callback = sio_loopback_underflow_callback;

    if ((err = soundio_instream_open(r->instream))) {
        printf("  FAIL - %s: open in: %s\n", p->label, soundio_strerror(err));
        result_free(r);
        return 0;
    }
    if ((err = soundio_outstream_open(r->outstream))) {
        printf("  FAIL - %s: open out: %s\n", p->label, soundio_strerror(err));
        result_free(r);
        return 0;
    }

    struct SioLoopbackConfig lc;
    memset(&lc, 0, sizeof(lc));
    lc.sample_rate = rate;
    lc.channel_count = 2;
    lc.format = SoundIoFormatFloat32NE;
    lc.target_depth_frames = p->target_frames > 0 ? p->target_frames : 2000;
    lc.ring_capacity_frames = p->engine_cap_frames > 0 ? p->engine_cap_frames : 16384;
    lc.prefill_frames = p->prefill_frames;
    lc.max_ppm = p->max_ppm;
    lc.slew_ppm_per_second = p->slew_ppm_per_second;
    r->engine = sio_loopback_create(&lc);
    if (!r->engine) {
        printf("  FAIL - %s: engine create\n", p->label);
        result_free(r);
        return 0;
    }
    r->instream->userdata = r->engine;
    r->outstream->userdata = r->engine;

    if ((err = soundio_instream_start(r->instream)) ||
        (err = soundio_outstream_start(r->outstream))) {
        printf("  FAIL - %s: stream start: %s\n", p->label, soundio_strerror(err));
        result_free(r);
        return 0;
    }

    /* Mirror the dummy backend's initial output ring fill. */
    soundio_deterministic_prime_output(r->outstream);

    int settle_ticks = p->settle_seconds * ticks_per_second;

#define SAMPLE_DEPTH() do {                                                 \
        struct SioLoopbackStats st;                                         \
        sio_loopback_stats(r->engine, &st);                                 \
        if (st.depth_frames < r->depth_min_all) r->depth_min_all = st.depth_frames; \
        if (st.depth_frames > r->depth_max_all) r->depth_max_all = st.depth_frames; \
        if (tick_index >= settle_ticks) {                                   \
            int cd = st.depth_control_frames;                              \
            if (cd < r->depth_min_after_settle)                            \
                r->depth_min_after_settle = cd;                            \
            if (cd > r->depth_max_after_settle)                            \
                r->depth_max_after_settle = cd;                            \
            if (st.correction_ppm < r->corr_min_after_settle)             \
                r->corr_min_after_settle = st.correction_ppm;              \
            if (st.correction_ppm > r->corr_max_after_settle)             \
                r->corr_max_after_settle = st.correction_ppm;              \
        }                                                                   \
    } while (0)

    long tick_index = 0;
    for (int t = 0; t < pre_ticks; t += 1, tick_index += 1) {
        r->in_clock_frames += soundio_deterministic_tick_input(r->instream);
        r->out_clock_frames += soundio_deterministic_tick_output(r->outstream);
        SAMPLE_DEPTH();
    }

    if (p->pause_at_seconds >= 0.0) {
        r->pause_ran = 1;
        soundio_instream_pause(r->instream, true);
        soundio_outstream_pause(r->outstream, true);
        for (int q = 0; q < p->pause_ticks; q += 1) {
            soundio_deterministic_tick_input(r->instream);
            soundio_deterministic_tick_output(r->outstream);
        }
        soundio_instream_pause(r->instream, false);
        soundio_outstream_pause(r->outstream, false);

        /* New round: drop stale PCM, re-prefill, reset estimator. The
         * deterministic device rings are flushed as well. */
        sio_loopback_reset_round(r->engine);
        soundio_deterministic_reset_input(r->instream);
        soundio_deterministic_reset_output(r->outstream);
        r->capture_at_resume = cfg->captured_frames;

        settle_ticks = p->settle_seconds * ticks_per_second;
        tick_index = 0;
        for (int t = 0; t < post_ticks; t += 1, tick_index += 1) {
            r->in_clock_frames += soundio_deterministic_tick_input(r->instream);
            r->out_clock_frames += soundio_deterministic_tick_output(r->outstream);
            SAMPLE_DEPTH();
        }
    }
#undef SAMPLE_DEPTH

    sio_loopback_stats(r->engine, &r->lb);
    r->captured_frames = cfg->captured_frames;
    r->source_frames = r->source.logged;
    r->det_read_frames = cfg->read_frames;
    r->det_write_frames = cfg->write_frames;
    r->det_read_segments = cfg->read_segments;
    r->det_write_segments = cfg->write_segments;
    r->det_underruns = cfg->output_underruns;
    r->det_overflows = cfg->input_overflows;
    r->prime_frames = cfg->out_ring_frames;
    r->setup_ok = 1;

    soundio_device_unref(in_device);
    soundio_device_unref(out_device);
    /* Keep streams/engine/soundio alive until the caller has inspected the
     * result; result_free() tears everything down. */
    return 1;
}

/* ------------------------------------------------------------------------- */
/* Signal analysis                                                           */

/* Phase-robust match of buf[channel] over [start, start+frames) to a sine at
 * cycles_per_frame. Fits x ~= a*sin(ang) + b*cos(ang) by least squares and
 * returns sqrt(explained_energy / total_energy) in [0,1]; a clean same-
 * frequency tone returns ~1 regardless of its phase at the window start. */
static double sine_match(const float *buf, long start, long frames,
        int channel, double cycles_per_frame) {
    double sxx = 0.0, ss = 0.0, cc = 0.0, sc = 0.0;
    double sxy_s = 0.0, sxy_c = 0.0;
    for (long k = 0; k < frames; k += 1) {
        double x = (double)buf[(size_t)(start + k) * 2 + channel];
        double ang = 2.0 * DTEST_PI * cycles_per_frame * (double)k;
        double ys = sin(ang);
        double yc = cos(ang);
        sxx += x * x;
        ss += ys * ys;
        cc += yc * yc;
        sc += ys * yc;
        sxy_s += x * ys;
        sxy_c += x * yc;
    }
    double det = ss * cc - sc * sc;
    if (det <= 0.0 || sxx <= 0.0)
        return 0.0;
    double a = (sxy_s * cc - sxy_c * sc) / det;
    double b = (ss * sxy_c - sc * sxy_s) / det;
    double explained = a * a * ss + 2.0 * a * b * sc + b * b * cc;
    double q = explained / sxx;
    if (q > 1.0) q = 1.0;
    if (q < 0.0) q = 0.0;
    return sqrt(q);
}

static long count_zero_crossings(const float *buf, long start, long end,
        int channel) {
    long crossings = 0;
    int prev_sign = 0;
    for (long k = start; k < end; k += 1) {
        double v = buf[(size_t)k * 2 + channel];
        int sign = (v > 0.0) ? 1 : ((v < 0.0) ? -1 : 0);
        if (sign != 0 && prev_sign != 0 && sign != prev_sign)
            crossings += 1;
        if (sign != 0)
            prev_sign = sign;
    }
    return crossings;
}

static double rms_channel(const float *buf, long start, long end, int channel) {
    double sum = 0.0;
    long n = end - start;
    for (long k = start; k < end; k += 1) {
        double v = buf[(size_t)k * 2 + channel];
        sum += v * v;
    }
    return sqrt(sum / (double)(n > 0 ? n : 1));
}

/* ------------------------------------------------------------------------- */
/* Scenario tests                                                            */

static void test_exact_identity_segmented(void) {
    printf("\n[1] zero drift, weird segments: exact known L/R waveform\n");
    struct DriftParams p;
    memset(&p, 0, sizeof(p));
    p.label = "exact";
    p.rate = 48000;
    p.in_ppm = 0;
    p.out_ppm = 0;
    p.period_frames = 480;
    p.in_segment_max = 7;
    p.out_segment_max = 13;
    p.in_ring_frames = 4096;
    p.out_ring_frames = 512;
    p.target_frames = 2000;
    p.engine_cap_frames = 16384;
    p.prefill_frames = 2000;
    p.max_ppm = 0;            /* step locked to exactly 1.0 */
    p.slew_ppm_per_second = 0.0;
    p.freq_l = 3.0;
    p.freq_r = 5.0;
    p.amplitude = 0.5;
    p.total_seconds = 4;
    p.pause_at_seconds = -1.0;
    p.settle_seconds = 0;
    p.depth_band = 0;
    p.max_zero_frames = 0;
    p.check_waveform = 0;
    p.exact_identity = 1;

    struct DriftResult r;
    if (!run_scenario(&p, &r))
        return;

    check(r.setup_ok, "scenario setup");
    check(r.captured_frames == r.out_clock_frames,
            "captured %ld == output clock %ld frames",
            r.captured_frames, r.out_clock_frames);
    check(r.source_frames == r.in_clock_frames,
            "source log %ld == input clock %ld frames",
            r.source_frames, r.in_clock_frames);
    check(r.lb.device_input_frames == r.det_read_frames,
            "engine input count %ld == backend read count %ld "
            "(segmented begin/end never double counts)",
            r.lb.device_input_frames, r.det_read_frames);
    check(r.lb.output_frames == r.det_write_frames,
            "engine output count %ld == backend write count %ld",
            r.lb.output_frames, r.det_write_frames);
    check(r.det_read_segments > r.active_ticks * 5,
            "read path actually segmented: %ld segments over %ld ticks",
            r.det_read_segments, r.active_ticks);
    check(r.det_write_segments > r.active_ticks * 30,
            "write path actually segmented: %ld segments over %ld ticks",
            r.det_write_segments, r.active_ticks);
    check(r.det_underruns == 0 && r.det_overflows == 0,
            "no device underrun/overflow (under=%ld over=%ld)",
            r.det_underruns, r.det_overflows);
    check(r.lb.zero_frames == 0, "no zero-filled output frames (%ld)",
            r.lb.zero_frames);
    check(r.lb.overflow_events == 0, "engine ring never overflowed (%ld)",
            r.lb.overflow_events);

    if (p.exact_identity) {
        long first_mismatch = -1;
        int mismatch_channel = -1;
        float expected_value = 0.0f, got_value = 0.0f;
        long N = r.captured_frames;
        for (long j = 0; j < N; j += 1) {
            for (int ch = 0; ch < 2; ch += 1) {
                float expected = (j < p.prefill_frames) ? 0.0f :
                    r.source_log[(size_t)(j - p.prefill_frames) * 2 + ch];
                float got = r.capture[(size_t)j * 2 + ch];
                if (fabsf(got - expected) > 1e-6f) {
                    if (first_mismatch < 0) {
                        first_mismatch = j;
                        mismatch_channel = ch;
                        expected_value = expected;
                        got_value = got;
                    }
                }
            }
        }
        check(first_mismatch < 0,
                "exact L/R waveform after %d-frame prefill matches known "
                "source for all %ld frames (first mismatch at frame %ld ch %d "
                "exp %.7f got %.7f)",
                p.prefill_frames, N, first_mismatch, mismatch_channel,
                expected_value, got_value);

        /* Channel mapping sanity on the exact stream: L carries the 3 Hz
         * tone and R the 5 Hz tone, not swapped. */
        long win_start = p.prefill_frames + 24000;
        long win_end = N - 2400;
        if (win_end > win_start + 48000) {
            long zc_l = count_zero_crossings(r.capture, win_start, win_end, 0);
            long zc_r = count_zero_crossings(r.capture, win_start, win_end, 1);
            double span_s = (double)(win_end - win_start) / (double)p.rate;
            double fl = (double)zc_l / (2.0 * span_s);
            double fr = (double)zc_r / (2.0 * span_s);
            check(fabs(fl - p.freq_l) < 0.15 * p.freq_l,
                    "left track frequency %.2f Hz ~ known %.1f Hz (zc=%ld)",
                    fl, p.freq_l, zc_l);
            check(fabs(fr - p.freq_r) < 0.15 * p.freq_r,
                    "right track frequency %.2f Hz ~ known %.1f Hz (zc=%ld)",
                    fr, p.freq_r, zc_r);
            check(zc_r > zc_l, "right track (5 Hz) crosses more than left (3 Hz)");
        }
    }

    result_free(&r);
}

static void run_drift_direction(const char *label, int in_ppm, int out_ppm,
        int long_seconds) {
    printf("\n[drift] %s (in=%+d ppm out=%+d ppm, %ds)\n",
            label, in_ppm, out_ppm, long_seconds);
    struct DriftParams p;
    memset(&p, 0, sizeof(p));
    p.label = label;
    p.rate = 48000;
    p.in_ppm = in_ppm;
    p.out_ppm = out_ppm;
    p.period_frames = 480;
    p.in_segment_max = 31;
    p.out_segment_max = 17;
    p.in_ring_frames = 4096;
    p.out_ring_frames = 512;
    p.target_frames = 2000;
    p.engine_cap_frames = 16384;
    p.prefill_frames = 2000;
    p.max_ppm = 5000;
    p.slew_ppm_per_second = 1.0e9; /* test convergence: no slew holdback */
    p.freq_l = 3.0;
    p.freq_r = 5.0;
    p.amplitude = 0.5;
    p.total_seconds = long_seconds;
    p.pause_at_seconds = -1.0;
    p.settle_seconds = 2;
    p.depth_band = 350;
    p.max_zero_frames = 64;
    p.check_waveform = 1;
    p.exact_identity = 0;

    struct DriftResult r;
    if (!run_scenario(&p, &r))
        return;

    int expected_correction = in_ppm - out_ppm;
    check(r.setup_ok, "scenario setup");
    check(r.captured_frames == r.out_clock_frames,
            "output frame count %ld == clock %ld",
            r.captured_frames, r.out_clock_frames);
    check(r.lb.device_input_frames == r.det_read_frames &&
          r.lb.output_frames == r.det_write_frames,
            "segmented frame accounting reconciles (in %ld/%ld out %ld/%ld)",
            r.lb.device_input_frames, r.det_read_frames,
            r.lb.output_frames, r.det_write_frames);
    check(r.det_overflows == 0, "deterministic input ring never overflowed (%ld)",
            r.det_overflows);

    check(r.depth_min_after_settle >= p.target_frames - p.depth_band &&
          r.depth_max_after_settle <= p.target_frames + p.depth_band,
            "depth after settle in [%d,%d]: observed [%d,%d] target=%d",
            p.target_frames - p.depth_band, p.target_frames + p.depth_band,
            r.depth_min_after_settle, r.depth_max_after_settle,
            p.target_frames);
    check(abs(r.lb.correction_ppm - expected_correction) <= 400,
            "converged correction %d ppm near true clock difference %+d ppm",
            r.lb.correction_ppm, expected_correction);
    check(r.lb.zero_frames <= p.max_zero_frames,
            "starvation zero frames %ld <= %ld",
            r.lb.zero_frames, p.max_zero_frames);

    if (p.check_waveform && r.captured_frames > (long)p.rate * 3) {
        long start = (long)p.rate * 1;
        long end = r.captured_frames - (long)p.rate / 2;
        double q = (double)(1000000 + in_ppm) / (double)(1000000 + out_ppm);
        double cpf_l = p.freq_l / (double)p.rate * q;
        double cpf_r = p.freq_r / (double)p.rate * q;
        double corr_l = sine_match(r.capture, start, end - start, 0, cpf_l);
        double corr_r = sine_match(r.capture, start, end - start, 1, cpf_r);
        check(corr_l > 0.95,
                "left track matches known %.1f Hz slow sine "
                "(match=%.4f at expected resampled rate)", p.freq_l, corr_l);
        check(corr_r > 0.95,
                "right track matches known %.1f Hz slow sine "
                "(match=%.4f at expected resampled rate)", p.freq_r, corr_r);
        double corr_l_wrong = sine_match(r.capture, start, end - start, 0, cpf_r);
        check(corr_l_wrong < 0.25,
                "left track does not carry the right tone (cross match=%.4f)",
                corr_l_wrong);
        double rms_l = rms_channel(r.capture, start, end, 0);
        double rms_r = rms_channel(r.capture, start, end, 1);
        check(rms_l > 0.20 && rms_l < 0.60 && rms_r > 0.20 && rms_r < 0.60,
                "track amplitudes preserved (rms L=%.3f R=%.3f, expect ~0.35)",
                rms_l, rms_r);
    }

    printf("    stats: depth=[%d,%d] final=%d corr=%+d ppm step=%.6f "
            "zero=%ld seg=%ld/%ld\n",
            r.depth_min_all, r.depth_max_all, r.lb.depth_frames,
            r.lb.correction_ppm, r.lb.step, r.lb.zero_frames,
            r.det_read_segments, r.det_write_segments);

    result_free(&r);
}

static void test_pause_once(void) {
    printf("\n[pause] one pause/resume with +1000 ppm drift\n");
    struct DriftParams p;
    memset(&p, 0, sizeof(p));
    p.label = "pause";
    p.rate = 48000;
    p.in_ppm = 1000;
    p.out_ppm = 0;
    p.period_frames = 480;
    p.in_segment_max = 11;
    p.out_segment_max = 19;
    p.in_ring_frames = 4096;
    p.out_ring_frames = 512;
    p.target_frames = 2000;
    p.engine_cap_frames = 16384;
    p.prefill_frames = 2000;
    p.max_ppm = 5000;
    p.slew_ppm_per_second = 1.0e9;
    p.freq_l = 3.0;
    p.freq_r = 5.0;
    p.amplitude = 0.5;
    p.total_seconds = 0;
    p.pause_at_seconds = 5.0;
    p.pause_ticks = 50; /* 0.5 s of frozen virtual clocks */
    p.post_seconds = 6;
    p.settle_seconds = 2;
    p.depth_band = 400;
    p.max_zero_frames = 256;
    p.check_waveform = 1;
    p.exact_identity = 0;

    struct DriftResult r;
    if (!run_scenario(&p, &r))
        return;

    check(r.pause_ran, "pause schedule executed");
    check(r.lb.reset_count == 1, "engine reset_round called exactly once (%ld)",
            r.lb.reset_count);
    check(r.captured_frames == r.out_clock_frames,
            "counts exact across pause: captured %ld == active output clock %ld "
            "(paused ticks contribute 0)", r.captured_frames, r.out_clock_frames);
    check(r.lb.device_input_frames == r.det_read_frames &&
          r.lb.output_frames == r.det_write_frames,
            "frame accounting reconciles across the reset boundary");
    check(r.det_underruns == 0, "no backend underrun around resume (%ld)",
            r.det_underruns);
    check(r.depth_min_after_settle >= p.target_frames - p.depth_band &&
          r.depth_max_after_settle <= p.target_frames + p.depth_band,
            "depth re-converges after resume: [%d,%d] target=%d",
            r.depth_min_after_settle, r.depth_max_after_settle, p.target_frames);
    check(abs(r.lb.correction_ppm - (p.in_ppm - p.out_ppm)) <= 500,
            "estimator re-converged after reset: corr=%+d ppm",
            r.lb.correction_ppm);

    /* Immediately after resume the new round re-prefills silence: the first
     * ~target frames captured after the resume offset must be (near) zero,
     * proving stale PCM was discarded instead of mixed into the new round. */
    long resume = r.capture_at_resume;
    long silence_check_end = resume + p.target_frames - 128;
    int silence_ok = 1;
    double max_abs = 0.0;
    if (silence_check_end <= r.captured_frames && resume >= 0) {
        for (long k = resume + 64; k < silence_check_end; k += 1) {
            for (int ch = 0; ch < 2; ch += 1) {
                double v = fabs((double)r.capture[(size_t)k * 2 + ch]);
                if (v > max_abs) max_abs = v;
            }
        }
        silence_ok = max_abs < 1.0e-4;
    } else {
        silence_ok = 0;
    }
    check(silence_ok,
            "post-resume prefill region is silence (max|sample|=%.2e) at "
            "capture offset %ld", max_abs, resume);

    /* After the prefill the known slow sine must be back on both tracks with
     * the expected resampled frequency (continuous virtual source phase). */
    if (r.captured_frames > resume + (long)p.rate * 3) {
        long start = resume + p.target_frames + (long)p.rate * 2;
        long end = r.captured_frames - (long)p.rate;
        if (end > start + 48000) {
            double q = (double)(1000000 + p.in_ppm) /
                (double)(1000000 + p.out_ppm);
            double cpf_l = p.freq_l / (double)p.rate * q;
            double match_l = sine_match(r.capture, start, end - start, 0, cpf_l);
            check(match_l > 0.90,
                    "post-pause left track resumes known sine (match=%.4f)",
                    match_l);
        }
    }

    printf("    pause stats: resume_cap=%ld final depth=%d corr=%+d "
            "zero=%ld capture=%ld\n",
            resume, r.lb.depth_frames, r.lb.correction_ppm,
            r.lb.zero_frames, r.captured_frames);
    result_free(&r);
}

/* ------------------------------------------------------------------------- */
/* Controller configuration unit tests (no SoundIo needed)                   */

static void test_controller_limits_and_slew(void) {
    printf("\n[controller] configurable max ppm and change rate\n");
    struct SioLoopbackConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.sample_rate = 48000;
    cfg.channel_count = 2;
    cfg.format = SoundIoFormatFloat32NE;
    cfg.target_depth_frames = 1000;
    cfg.ring_capacity_frames = 8192;
    cfg.prefill_frames = 1000;
    cfg.max_ppm = 100;
    cfg.slew_ppm_per_second = 10.0; /* 0.1 ppm per 10 ms callback */

    struct SioLoopback *lb = sio_loopback_create(&cfg);
    check(lb != NULL, "engine created");

    /* Push a large depth error: 6000 frames pending vs target 1000. */
    int pushed = sio_loopback_push_silence(lb, 5000);
    check(pushed == 5000, "push 5000 frames (got %d)", pushed);

    struct SioLoopbackStats st;
    sio_loopback_stats(lb, &st);
    check(st.depth_frames == 6000, "depth measured at 6000 (got %d)",
            st.depth_frames);

    int max_seen = 0;
    int prev_corr = 0;
    int max_step_change = 0;
    for (int i = 0; i < 100; i += 1) {
        sio_loopback_control_update(lb, 480);
        sio_loopback_stats(lb, &st);
        if (abs(st.correction_ppm) > max_seen)
            max_seen = abs(st.correction_ppm);
        int delta = abs(st.correction_ppm - prev_corr);
        if (delta > max_step_change)
            max_step_change = delta;
        prev_corr = st.correction_ppm;
    }
    check(max_seen <= 100, "correction never exceeds configured max_ppm=100 "
            "(max seen %d)", max_seen);
    /* With a 0.1 ppm/callback slew and integer-rounded stats the reported
     * integer correction moves at most ~1 unit per callback; over 100
     * callbacks the continuous state advances ~10 ppm. */
    check(max_step_change <= 1, "integer correction changes by at most 1 "
            "frame per 10 ms callback under slew=10 ppm/s (max delta %d)",
            max_step_change);
    check(abs(st.correction_ppm - 10) <= 3,
            "slew ramps correction toward the clamp at 10 ppm/s: after 1 s "
            "corr=%d (expected ~10)", st.correction_ppm);

    for (int i = 0; i < 10000; i += 1)
        sio_loopback_control_update(lb, 480);
    sio_loopback_stats(lb, &st);
    check(st.correction_ppm == 100,
            "correction reaches and holds the max_ppm clamp (corr=%d)",
            st.correction_ppm);

    /* Instant slew (rate <= 0) jumps straight to the clamped target. */
    sio_loopback_destroy(lb);
    cfg.slew_ppm_per_second = 0.0;
    lb = sio_loopback_create(&cfg);
    sio_loopback_push_silence(lb, 5000);
    sio_loopback_control_update(lb, 480);
    sio_loopback_stats(lb, &st);
    check(st.correction_ppm == 100,
            "slew disabled: correction immediately clamps to +100 ppm "
            "(got %d)", st.correction_ppm);

    /* Negative depth error drives the negative clamp. */
    sio_loopback_reset_round(lb);
    /* reset re-seeds prefill=1000; drain the ring by rendering. */
    float out[480 * 2];
    for (int i = 0; i < 4; i += 1)
        sio_loopback_render_float(lb, out, 480);
    sio_loopback_control_update(lb, 480);
    sio_loopback_stats(lb, &st);
    check(st.correction_ppm < 0,
            "depth below target commands negative correction (corr=%d)",
            st.correction_ppm);

    sio_loopback_destroy(lb);
}

static void test_underflow_zero_fill(void) {
    printf("\n[underflow] output starvation renders zeros, never repeats\n");
    struct SioLoopbackConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.sample_rate = 48000;
    cfg.channel_count = 2;
    cfg.format = SoundIoFormatFloat32NE;
    cfg.target_depth_frames = 64;
    cfg.ring_capacity_frames = 1024;
    cfg.prefill_frames = 16;
    cfg.max_ppm = 1000;
    cfg.slew_ppm_per_second = 0.0;

    struct SioLoopback *lb = sio_loopback_create(&cfg);
    check(lb != NULL, "engine created with 16-frame prefill");

    float out[256 * 2];
    int rendered = sio_loopback_render_float(lb, out, 256);
    check(rendered == 256, "render always returns the requested frame count");

    int all_zero = 1;
    for (int i = 0; i < 256 * 2; i += 1) {
        if (out[i] != 0.0f) {
            all_zero = 0;
            break;
        }
    }
    check(all_zero, "starved output is filled with zeros (no stale/repeated PCM)");

    struct SioLoopbackStats st;
    sio_loopback_stats(lb, &st);
    check(st.zero_frames > 0, "zero-frame counter advanced (%ld)",
            st.zero_frames);

    /* After fresh data arrives, rendering produces that data again and the
     * phase keeps advancing (no jump-back / frame repeat). */
    float input[64 * 2];
    for (int f = 0; f < 64; f += 1) {
        input[f * 2 + 0] = 0.25f;
        input[f * 2 + 1] = -0.25f;
    }
    int pushed = sio_loopback_push_float(lb, input, 64);
    check(pushed == 64, "push fresh frames after starvation");
    float out2[64 * 2];
    sio_loopback_render_float(lb, out2, 64);
    int saw_data = 0;
    for (int i = 0; i < 64 * 2; i += 1) {
        if (out2[i] != 0.0f)
            saw_data = 1;
    }
    check(saw_data, "new PCM is rendered after the zero-fill gap");
    sio_loopback_destroy(lb);
}

/* ------------------------------------------------------------------------- */
/* Long-run contrast: compensated vs always-1:1 / enlarge-ring-only           */

/* Run one long-run arm and print its measured behavior. */
static void long_run_arm(const char *label, int in_ppm, int out_ppm, int secs,
        int target, int cap, int prefill, int out_ring, int in_ring,
        int max_ppm, double slew, struct DriftResult *r) {
    struct DriftParams p;
    memset(&p, 0, sizeof(p));
    p.label = label;
    p.rate = 48000;
    p.in_ppm = in_ppm;
    p.out_ppm = out_ppm;
    p.period_frames = 480;
    p.in_segment_max = 64;
    p.out_segment_max = 64;
    p.in_ring_frames = in_ring > 0 ? in_ring : 8192;
    p.out_ring_frames = out_ring > 0 ? out_ring : 1024;
    p.target_frames = target;
    p.engine_cap_frames = cap;
    p.prefill_frames = prefill > 0 ? prefill : target;
    p.max_ppm = max_ppm;
    p.slew_ppm_per_second = slew;
    p.freq_l = 2.0;   /* deliberately slow sine */
    p.freq_r = 3.0;
    p.amplitude = 0.5;
    p.total_seconds = secs;
    p.pause_at_seconds = -1.0;
    p.settle_seconds = secs >= 10 ? 3 : 2;
    p.depth_band = 0;
    p.max_zero_frames = 1L << 62; /* not asserted tightly here */
    p.check_waveform = 0;
    p.exact_identity = 0;
    if (!run_scenario(&p, r))
        return;
    int band_err = 0;
    if (r->depth_min_after_settle != INT_MAX) {
        int lo = target - r->depth_min_after_settle;
        int hi = r->depth_max_after_settle - target;
        band_err = lo > hi ? lo : hi;
        if (band_err < 0) band_err = 0;
    }
    printf("    %-24s in=%+6d out=%+6d %3ds | finalDepth=%8d "
            "ctlDepth=[%d,%d] bandErrMax=%6d | corrRange=[%+d,%+d] "
            "finalCorr=%+7d step=%.6f | zero=%9ld devOver=%6ld | "
            "inClk=%ld outClk=%ld accAccount=%ld\n",
            label, in_ppm, out_ppm, secs, r->lb.depth_frames,
            r->depth_min_after_settle, r->depth_max_after_settle, band_err,
            r->corr_min_after_settle == INT_MAX ? 0 : r->corr_min_after_settle,
            r->corr_max_after_settle == INT_MIN ? 0 : r->corr_max_after_settle,
            r->lb.correction_ppm, r->lb.step, r->lb.zero_frames,
            r->det_overflows, r->in_clock_frames, r->out_clock_frames,
            r->lb.device_input_frames - r->lb.output_frames);
}

static void test_long_run_comparison(int quick) {
    int secs = quick ? 4 : 30;
    int band = quick ? 500 : 300;
    printf("\n[long-run] %ds drift contrast (slow 2/3 Hz sines)\n", secs);

    struct DriftResult comp_pos;
    long_run_arm("compensated +3000", +3000, 0, secs, 2400, 20000, 2400,
            1024, 8192, 6000, 1.0e9, &comp_pos);
    check(comp_pos.setup_ok, "compensated positive-drift arm ran");
    check(comp_pos.depth_min_after_settle >= 2400 - band &&
          comp_pos.depth_max_after_settle <= 2400 + band,
            "COMPENSATED +drift keeps controlled depth near target 2400 "
            "(observed [%d,%d], band +-%d)",
            comp_pos.depth_min_after_settle, comp_pos.depth_max_after_settle, band);
    check(comp_pos.corr_min_after_settle <= 3000 + (quick ? 4000 : 600) &&
          comp_pos.corr_max_after_settle >= 3000 - (quick ? 4000 : 600),
            "COMPENSATED +drift correction settles around +3000 ppm "
            "(settled range [%+d,%+d])",
            comp_pos.corr_min_after_settle, comp_pos.corr_max_after_settle);
    check(comp_pos.lb.zero_frames == 0,
            "COMPENSATED +drift has no zero-fill frames (%ld)",
            comp_pos.lb.zero_frames);
    result_free(&comp_pos);

    struct DriftResult comp_neg;
    long_run_arm("compensated -3000", -3000, 0, secs, 2400, 20000, 2400,
            1024, 8192, 6000, 1.0e9, &comp_neg);
    check(comp_neg.setup_ok, "compensated negative-drift arm ran");
    check(comp_neg.depth_min_after_settle >= 2400 - band &&
          comp_neg.depth_max_after_settle <= 2400 + band,
            "COMPENSATED -drift keeps controlled depth near target 2400 "
            "(observed [%d,%d], band +-%d)",
            comp_neg.depth_min_after_settle, comp_neg.depth_max_after_settle, band);
    check(comp_neg.corr_min_after_settle <= -3000 + (quick ? 4000 : 600) &&
          comp_neg.corr_max_after_settle >= -3000 - (quick ? 4000 : 600),
            "COMPENSATED -drift correction settles around -3000 ppm "
            "(settled range [%+d,%+d])",
            comp_neg.corr_min_after_settle, comp_neg.corr_max_after_settle);
    check(comp_neg.lb.zero_frames == 0,
            "COMPENSATED -drift has no zero-fill frames (%ld)",
            comp_neg.lb.zero_frames);
    result_free(&comp_neg);

    /* Always-1:1 with an oversized ring ("just enlarge the ring"): depth
     * integrates the drift forever; the accounting identity
     * depth == prefill + input_count - output_count must hold exactly and
     * the final depth must have moved by the accumulated drift. */
    struct DriftResult one2one_pos;
    long_run_arm("1:1 big ring +3000", +3000, 0, secs, 2400, 4000000, 2400,
            1024, 8192, 0, 0.0, &one2one_pos);
    check(one2one_pos.setup_ok, "1:1 big-ring positive arm ran");
    long account_depth = 2400 + one2one_pos.lb.device_input_frames -
        one2one_pos.lb.output_frames;
    check(labs(account_depth - (long)one2one_pos.lb.depth_frames) <= 2,
            "1:1 depth accounting identity holds (predicted %ld vs stat %d)",
            account_depth, one2one_pos.lb.depth_frames);
    long drift_integral = one2one_pos.in_clock_frames - one2one_pos.out_clock_frames;
    long baseline_after_prime = 2400 - (long)one2one_pos.prime_frames;
    long expected_depth = baseline_after_prime + drift_integral;
    check(labs((long)one2one_pos.lb.depth_frames - expected_depth) <= 8,
            "1:1 depth drift matches the accumulated clock difference "
            "(depth=%d expected~%ld; drift integral=%ld frames over %ds)",
            one2one_pos.lb.depth_frames, expected_depth, drift_integral, secs);
    check(drift_integral > (quick ? 200 : 3000),
            "long run shows a sizable 1:1 deviation: %ld frames of "
            "uncompensated drift (%.1f ms of latency shift at 48 kHz)",
            drift_integral, (double)drift_integral / 48.0);
    check(one2one_pos.lb.correction_ppm == 0,
            "1:1 arm never corrects (corr=%d)", one2one_pos.lb.correction_ppm);
    result_free(&one2one_pos);

    /* Always-1:1 under strong negative drift with a small engine ring: the
     * ring empties and the output zero-fills (the failure compensation
     * removes). The deterministic output ring stays larger than one period
     * so the callback demand tracks the output clock; the small ENGINE
     * prefill makes starvation happen within even the quick run. */
    struct DriftResult one2one_neg;
    long_run_arm("1:1 small ring -10000", -10000, 0, secs, 1024, 8192, 1024,
            512, 4096, 0, 0.0, &one2one_neg);
    check(one2one_neg.setup_ok, "1:1 negative small-ring arm ran");
    check(one2one_neg.lb.zero_frames > (quick ? 200 : 2000),
            "1:1 negative drift starves the loop and zero-fills %ld frames "
            "(compensated arm had 0)", one2one_neg.lb.zero_frames);
    check(one2one_neg.lb.depth_frames <= 512,
            "1:1 negative drift drains the ring toward zero (final depth=%d)",
            one2one_neg.lb.depth_frames);
    result_free(&one2one_neg);

    /* Bounded engine ring with strong positive drift and no compensation:
     * the loop ring fills, the input side cannot hand frames to the engine
     * fast enough and the deterministic device reports overflow (the same
     * condition the original example turns into a "ring buffer overflow"
     * abort). The device rings stay above one period; the small ENGINE cap
     * plus the large drift drive the failure quickly even in quick mode. */
    struct DriftResult bounded_pos;
    long_run_arm("1:1 bounded ring +50000", +50000, 0, secs, 1024, 2048, 1024,
            1024, 2048, 0, 0.0, &bounded_pos);
    check(bounded_pos.setup_ok, "bounded 1:1 positive arm ran");
    check(bounded_pos.det_overflows > 0 ||
          bounded_pos.lb.depth_frames >= 2048 - 64,
            "bounded 1:1 positive drift fills the ring and drops input "
            "(device overflows=%ld, engine depth=%d/2048)",
            bounded_pos.det_overflows, bounded_pos.lb.depth_frames);
    result_free(&bounded_pos);

    printf("    -> Compensated arms stay within %d frames of target with zero\n"
           "       starvation; the 1:1/enlarge-only arms show the accumulated\n"
           "       drift ramp, continuous zero-fill or ring overflow above.\n",
           band);
}

/* ------------------------------------------------------------------------- */

int main(int argc, char **argv) {
    int quick = 0;
    for (int i = 1; i < argc; i += 1) {
        if (strcmp(argv[i], "--quick") == 0)
            quick = 1;
    }

    printf("drift_loopback: deterministic loopback compensation tests\n");

    test_exact_identity_segmented();
    run_drift_direction("positive drift", +1500, 0, quick ? 4 : 12);
    run_drift_direction("negative drift", -1500, 0, quick ? 4 : 12);
    run_drift_direction("both clocks drift", +1200, -400, quick ? 4 : 12);
    test_pause_once();
    test_controller_limits_and_slew();
    test_underflow_zero_fill();
    test_long_run_comparison(quick);

    printf("\n========================================\n");
    printf("drift_loopback: %d checks, %d failures\n", g_checks, g_failures);
    if (g_failures) {
        printf("DRIFT_TESTS_FAILED\n");
        return 1;
    }
    printf("DRIFT_TESTS_OK\n");
    return 0;
}

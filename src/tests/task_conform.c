/*
 * task_conform.c -- regression tests for the same-clock conform producer
 *
 * All input media is generated in-process by plain MLT producer callbacks:
 * images carry the material frame number and PCM carries the absolute source
 * sample number. No sound card, FFmpeg, or plugin module is required.
 */

#include "task_support/check.h"

#include <framework/mlt.h>

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ---- deterministic input fixture --------------------------------------- */

enum fixture_mode
{
    MODE_NORMAL = 0,
    MODE_FAIL_AUDIO, /* get_audio fails from fail_from on */
    MODE_BAD_FORMAT,
    MODE_BAD_RATE,
    MODE_BAD_CHANNELS,
    MODE_BAD_COUNT,
    MODE_NULL_BUFFER
};

struct src_state
{
    int rate;
    int channels;
    int length;
    int image_base;
    enum fixture_mode mode;
    int fail_from;
    long created;
    long destroyed;
    long image_calls;
    long audio_calls;
};

struct src_token
{
    struct src_state *state;
};

static void src_release(void *p)
{
    struct src_token *t = p;
    t->state->destroyed++;
    free(t);
}

static int src_get_audio(mlt_frame f,
                         void **data,
                         mlt_audio_format *fmt,
                         int *rate,
                         int *ch,
                         int *samples)
{
    mlt_properties p = MLT_FRAME_PROPERTIES(f);
    struct src_state *s = mlt_properties_get_data(p, "src.state", NULL);
    int pos = mlt_properties_get_int(p, "src.position");
    int64_t start = mlt_properties_get_int64(p, "src.start");
    int count = mlt_properties_get_int(p, "src.count");

    if (s->mode == MODE_FAIL_AUDIO && pos >= s->fail_from) {
        *data = NULL;
        *samples = 0;
        return 1;
    }

    float *v = mlt_pool_alloc(count * s->channels * sizeof(float));
    if (!v) {
        *data = NULL;
        return 1;
    }
    for (int i = 0; i < count; i++)
        for (int c = 0; c < s->channels; c++) {
            int64_t absolute = start + i;
            v[i * s->channels + c] = (float) absolute + 0.5f * (float) c;
        }

    int report_rate = s->rate;
    int report_ch = s->channels;
    int report_count = count;
    mlt_audio_format report_fmt = mlt_audio_f32le;
    if (s->mode == MODE_BAD_RATE)
        report_rate = s->rate + 1;
    if (s->mode == MODE_BAD_CHANNELS)
        report_ch = s->channels + 1;
    if (s->mode == MODE_BAD_COUNT)
        report_count = count + 1;
    if (s->mode == MODE_BAD_FORMAT)
        report_fmt = mlt_audio_s16;

    if (s->mode == MODE_NULL_BUFFER) {
        mlt_pool_release(v);
        *data = NULL;
        *fmt = report_fmt;
        *rate = report_rate;
        *ch = report_ch;
        *samples = report_count;
        return 0;
    }

    *data = v;
    *fmt = report_fmt;
    *rate = report_rate;
    *ch = report_ch;
    *samples = report_count;
    s->audio_calls++;
    mlt_frame_set_audio(f, v, mlt_audio_f32le, count * s->channels * (int) sizeof(float),
                        mlt_pool_release);
    return 0;
}

static int src_get_image(mlt_frame f,
                         uint8_t **v,
                         mlt_image_format *fmt,
                         int *w,
                         int *h,
                         int writable)
{
    (void) writable;
    mlt_properties p = MLT_FRAME_PROPERTIES(f);
    struct src_state *s = mlt_properties_get_data(p, "src.state", NULL);
    int pos = mlt_properties_get_int(p, "src.position");
    *w = 16;
    *h = 8;
    *fmt = mlt_image_yuv422;
    *v = mlt_pool_alloc(256);
    if (!*v)
        return 1;
    for (int i = 0; i < 256; i += 2) {
        (*v)[i] = (uint8_t) (s->image_base + pos);
        (*v)[i + 1] = 128;
    }
    s->image_calls++;
    mlt_frame_set_image(f, *v, 256, mlt_pool_release);
    return 0;
}

static int src_get_frame(mlt_producer p, mlt_frame *f, int track)
{
    (void) track;
    mlt_properties pp = MLT_PRODUCER_PROPERTIES(p);
    struct src_state *s = mlt_properties_get_data(pp, "src.state", NULL);
    int pos = mlt_producer_position(p);
    mlt_profile profile = mlt_service_profile(MLT_PRODUCER_SERVICE(p));
    int64_t start
        = mlt_audio_calculate_samples_to_position(mlt_profile_fps(profile), s->rate, pos);
    int64_t end
        = mlt_audio_calculate_samples_to_position(mlt_profile_fps(profile), s->rate, pos + 1);

    *f = mlt_frame_init(MLT_PRODUCER_SERVICE(p));
    if (!*f)
        return 1;
    mlt_frame_set_position(*f, pos);
    mlt_properties fp = MLT_FRAME_PROPERTIES(*f);
    mlt_properties_set_data(fp, "src.state", s, 0, NULL, NULL);
    mlt_properties_set_int64(fp, "src.start", start);
    mlt_properties_set_int(fp, "src.count", (int) (end - start));
    mlt_properties_set_int(fp, "src.position", pos);

    struct src_token *token = malloc(sizeof(*token));
    if (!token)
        return 1;
    token->state = s;
    s->created++;
    mlt_properties_set_data(fp, "src.token", token, 0, src_release, NULL);

    mlt_frame_push_get_image(*f, src_get_image);
    mlt_frame_push_audio(*f, src_get_audio);
    mlt_producer_prepare_next(p);
    return 0;
}

static mlt_profile make_profile(int num, int den)
{
    mlt_factory_init(".task-build/empty-modules");
    mlt_profile p = calloc(1, sizeof(*p));
    p->frame_rate_num = num;
    p->frame_rate_den = den;
    p->width = 16;
    p->height = 8;
    p->progressive = 1;
    p->sample_aspect_num = p->sample_aspect_den = 1;
    p->display_aspect_num = 2;
    p->display_aspect_den = 1;
    p->colorspace = 601;
    return p;
}

static mlt_producer make_source(mlt_profile profile, struct src_state *s)
{
    mlt_producer p = mlt_producer_new(profile);
    p->get_frame = src_get_frame;
    mlt_properties_set_data(MLT_PRODUCER_PROPERTIES(p), "src.state", s, 0, NULL, NULL);
    mlt_properties_set_int(MLT_PRODUCER_PROPERTIES(p), "length", s->length);
    mlt_producer_set_in_and_out(p, 0, s->length - 1);
    mlt_producer_set_speed(p, 1.0);
    return p;
}

/* ---- expected-value helpers --------------------------------------------- */

static float source_value(int64_t absolute, int channel)
{
    return (float) absolute + 0.5f * (float) channel;
}

static float expected_sample(int64_t global,
                             int source_rate,
                             int output_rate,
                             int channel,
                             int64_t source_total)
{
    double position = (double) global * (double) source_rate / (double) output_rate;
    int64_t i0 = (int64_t) floor(position);
    double fraction = position - (double) i0;
    float v0 = (i0 >= 0 && i0 < source_total) ? source_value(i0, channel) : 0.0f;
    float v1 = (i0 + 1 >= 0 && i0 + 1 < source_total) ? source_value(i0 + 1, channel) : 0.0f;
    return (float) (v0 * (1.0 - fraction) + v1 * fraction);
}

static int64_t source_total_samples(double fps, int rate, int64_t length)
{
    return mlt_audio_calculate_samples_to_position((float) fps, rate, length);
}

static int get_float_audio(mlt_frame f, void **buffer, int rate, int channels, int *count)
{
    mlt_audio_format fmt = mlt_audio_f32le;
    int r = rate, c = channels, n = 0;
    int error = mlt_frame_get_audio(f, buffer, &fmt, &r, &c, &n);
    if (!error) {
        TASK_CHECK(fmt == mlt_audio_f32le);
        TASK_CHECK(r == rate);
        TASK_CHECK(c == channels);
        *count = n;
    }
    return error;
}

static int get_marker(mlt_frame f)
{
    uint8_t *img = NULL;
    mlt_image_format fmt = mlt_image_yuv422;
    int w = 16, h = 8;
    TASK_CHECK(!mlt_frame_get_image(f, &img, &fmt, &w, &h, 0));
    TASK_CHECK(img != NULL);
    return img[0];
}

/* ---- clock group --------------------------------------------------------- */

static int clock_25_to_30(void)
{
    mlt_profile sp = make_profile(25, 1);
    mlt_profile op = make_profile(30, 1);
    struct src_state s = {200, 2, 10, 40, MODE_NORMAL, 0, 0, 0, 0, 0};
    mlt_producer source = make_source(sp, &s);
    mlt_producer cf = mlt_producer_conform(op, source, 200, 300, 2);
    TASK_CHECK(cf != NULL);
    TASK_CHECK(mlt_producer_get_length(cf) == 12); /* ceil(10 * 30 / 25) */
    TASK_CHECK(s.audio_calls == 0 && s.image_calls == 0);

    for (int n = 0; n < 12; n++) {
        mlt_producer_seek(cf, n);
        mlt_frame f = NULL;
        TASK_CHECK(!mlt_service_get_frame(MLT_PRODUCER_SERVICE(cf), &f, 0) && f);
        TASK_CHECK(mlt_frame_get_position(f) == n);
        int j = (int) floor(n * 25.0 / 30.0);
        TASK_CHECK(get_marker(f) == 40 + j);
        mlt_frame_close(f);
    }

    mlt_producer_close(cf);
    mlt_producer_close(source);
    mlt_profile_close(sp);
    mlt_profile_close(op);
    TASK_CHECK(s.created == s.destroyed);
    return 0;
}

static int clock_window_cross_frame(void)
{
    /* The task's worked example: 25fps/200Hz -> 30fps/300Hz. */
    mlt_profile sp = make_profile(25, 1);
    mlt_profile op = make_profile(30, 1);
    struct src_state s = {200, 2, 3, 40, MODE_NORMAL, 0, 0, 0, 0, 0};
    mlt_producer source = make_source(sp, &s);
    mlt_producer cf = mlt_producer_conform(op, source, 200, 300, 2);
    TASK_CHECK(cf != NULL);

    mlt_producer_seek(cf, 1);
    mlt_frame f = NULL;
    TASK_CHECK(!mlt_service_get_frame(MLT_PRODUCER_SERVICE(cf), &f, 0));

    void *audio = NULL;
    int count = 0;
    TASK_CHECK(!get_float_audio(f, &audio, 300, 2, &count));
    TASK_CHECK(count == 10); /* output frame 1 window is samples [10, 20) */
    float *v = audio;

    int64_t total = source_total_samples(25.0, 200, 3); /* 24 */
    for (int k = 0; k < count; k++)
        for (int c = 0; c < 2; c++) {
            float want = expected_sample(10 + k, 200, 300, c, total);
            TASK_CHECK(fabsf(v[k * 2 + c] - want) < 1e-6f);
        }

    /* First value: 2/3 interpolation between absolute source samples 6 and 7. */
    TASK_CHECK(fabsf(v[0] - expected_sample(10, 200, 300, 0, total)) < 1e-6f);
    TASK_CHECK(fabsf(v[0] - (6.0f + 2.0f / 3.0f)) < 1e-6f);
    /* It must not restart material frame 0 from its first sample. */
    TASK_CHECK(v[0] != source_value(0, 0));
    /* The window straddles material frames 0 and 1: both were fetched. */
    TASK_CHECK(s.audio_calls == 2);

    mlt_frame_close(f);
    mlt_producer_close(cf);
    mlt_producer_close(source);
    mlt_profile_close(sp);
    mlt_profile_close(op);
    TASK_CHECK(s.created == s.destroyed);
    return 0;
}

static int clock_ntsc_rates(void)
{
    /* 24000/1001 fps -> 30000/1001 fps, 24000Hz -> 48000Hz. */
    mlt_profile sp = make_profile(24000, 1001);
    mlt_profile op = make_profile(30000, 1001);
    struct src_state s = {24000, 1, 7, 40, MODE_NORMAL, 0, 0, 0, 0, 0};
    mlt_producer source = make_source(sp, &s);
    mlt_producer cf = mlt_producer_conform(op, source, 24000, 48000, 1);
    TASK_CHECK(cf != NULL);
    TASK_CHECK(mlt_producer_get_length(cf) == 9); /* ceil(7 * 30000 / 24000) */

    mlt_producer_seek(cf, 2);
    mlt_frame f = NULL;
    TASK_CHECK(!mlt_service_get_frame(MLT_PRODUCER_SERVICE(cf), &f, 0));
    int64_t b0 = mlt_audio_calculate_samples_to_position(30000.0f / 1001, 48000, 2);
    int64_t b1 = mlt_audio_calculate_samples_to_position(30000.0f / 1001, 48000, 3);
    void *audio = NULL;
    int count = 0;
    TASK_CHECK(!get_float_audio(f, &audio, 48000, 1, &count));
    TASK_CHECK(count == (int) (b1 - b0));

    int64_t total = source_total_samples(24000.0 / 1001, 24000, 7);
    float *v = audio;
    for (int k = 0; k < count; k++) {
        float want = expected_sample(b0 + k, 24000, 48000, 0, total);
        TASK_CHECK(fabsf(v[k] - want) < 1e-5f);
    }

    mlt_frame_close(f);
    mlt_producer_close(cf);
    mlt_producer_close(source);
    mlt_profile_close(sp);
    mlt_profile_close(op);
    return 0;
}

static int clock_44100_to_48000(void)
{
    mlt_profile sp = make_profile(25, 1);
    mlt_profile op = make_profile(25, 1);
    struct src_state s = {44100, 2, 4, 40, MODE_NORMAL, 0, 0, 0, 0, 0};
    mlt_producer source = make_source(sp, &s);
    mlt_producer cf = mlt_producer_conform(op, source, 44100, 48000, 2);
    TASK_CHECK(cf != NULL);
    TASK_CHECK(mlt_producer_get_length(cf) == 4);

    mlt_producer_seek(cf, 0);
    mlt_frame f = NULL;
    TASK_CHECK(!mlt_service_get_frame(MLT_PRODUCER_SERVICE(cf), &f, 0));
    void *audio = NULL;
    int count = 0;
    TASK_CHECK(!get_float_audio(f, &audio, 48000, 2, &count));
    TASK_CHECK(count == 1920); /* rounded window for frame 0 */

    int64_t total = source_total_samples(25.0, 44100, 4); /* 7056 */
    float *v = audio;
    TASK_CHECK(v[0] == 0.0f && v[1] == 0.5f);
    TASK_CHECK(fabsf(v[2] - expected_sample(1, 44100, 48000, 0, total)) < 1e-5f);
    mlt_frame_close(f);

    /* The final output sample interpolates against a neighbor past the end. */
    int64_t last_global
        = mlt_audio_calculate_samples_to_position(25.0, 48000, 4) - 1; /* 7679 */
    TASK_CHECK(last_global == 7679);
    float tail = expected_sample(last_global, 44100, 48000, 0, total);
    mlt_producer_seek(cf, 3);
    mlt_frame fl = NULL;
    TASK_CHECK(!mlt_service_get_frame(MLT_PRODUCER_SERVICE(cf), &fl, 0));
    void *al = NULL;
    int nl = 0;
    TASK_CHECK(!get_float_audio(fl, &al, 48000, 2, &nl));
    int64_t frame3_start = mlt_audio_calculate_samples_to_position(25.0, 48000, 3);
    float *vl = al;
    TASK_CHECK(fabsf(vl[(last_global - frame3_start) * 2] - tail) < 1e-5f);
    /* Its right neighbor is beyond the material length and therefore zero. */
    double tail_pos = (double) last_global * 44100.0 / 48000.0;
    TASK_CHECK((int64_t) floor(tail_pos) + 1 == total);
    mlt_frame_close(fl);
    mlt_producer_close(cf);
    mlt_producer_close(source);
    mlt_profile_close(sp);
    mlt_profile_close(op);
    return 0;
}

static int clock_tail_zero_and_last_video(void)
{
    /* Output runs longer than the material: 25fps/200Hz x3 -> 30fps/300Hz. */
    mlt_profile sp = make_profile(25, 1);
    mlt_profile op = make_profile(30, 1);
    struct src_state s = {200, 2, 3, 40, MODE_NORMAL, 0, 0, 0, 0, 0};
    mlt_producer source = make_source(sp, &s);
    mlt_producer cf = mlt_producer_conform(op, source, 200, 300, 2);
    TASK_CHECK(cf != NULL);
    TASK_CHECK(mlt_producer_get_length(cf) == 4);

    int64_t total = source_total_samples(25.0, 200, 3); /* 24 */

    /* Last output frame still maps to the rounded final material video frame. */
    mlt_producer_seek(cf, 3);
    mlt_frame f = NULL;
    TASK_CHECK(!mlt_service_get_frame(MLT_PRODUCER_SERVICE(cf), &f, 0));
    TASK_CHECK(get_marker(f) == 42); /* floor(3 * 25 / 30) = 2 */

    void *audio = NULL;
    int count = 0;
    TASK_CHECK(!get_float_audio(f, &audio, 300, 2, &count));
    int64_t start = mlt_audio_calculate_samples_to_position(30.0, 300, 3); /* 30 */
    TASK_CHECK(count == 10);
    float *v = audio;
    int zero_seen = 0;
    for (int k = 0; k < count; k++) {
        int64_t global = start + k;
        for (int c = 0; c < 2; c++) {
            float want = expected_sample(global, 200, 300, c, total);
            TASK_CHECK(fabsf(v[k * 2 + c] - want) < 1e-6f);
            if (want == 0.0f)
                zero_seen = 1;
        }
    }
    TASK_CHECK(zero_seen); /* global sample 36 maps exactly to source index 24 */

    /* The tail must be silence, not a replay of material frame 2's PCM. */
    mlt_producer_seek(cf, 2);
    mlt_frame f2 = NULL;
    TASK_CHECK(!mlt_service_get_frame(MLT_PRODUCER_SERVICE(cf), &f2, 0));
    void *a2 = NULL;
    int n2 = 0;
    TASK_CHECK(!get_float_audio(f2, &a2, 300, 2, &n2));
    TASK_CHECK(memcmp(a2, v, (size_t) count * 2 * sizeof(float)) != 0);

    mlt_frame_close(f2);
    mlt_frame_close(f);
    mlt_producer_close(cf);
    mlt_producer_close(source);
    mlt_profile_close(sp);
    mlt_profile_close(op);
    TASK_CHECK(s.created == s.destroyed);
    return 0;
}

/* ---- lazy group ---------------------------------------------------------- */

static int lazy_construction_decodes_nothing(void)
{
    mlt_profile sp = make_profile(25, 1);
    mlt_profile op = make_profile(30, 1);
    struct src_state s = {200, 2, 5, 40, MODE_NORMAL, 0, 0, 0, 0, 0};
    mlt_producer source = make_source(sp, &s);
    mlt_producer cf = mlt_producer_conform(op, source, 200, 300, 2);
    TASK_CHECK(cf != NULL);
    TASK_CHECK(s.created == 0 && s.destroyed == 0);
    TASK_CHECK(s.image_calls == 0 && s.audio_calls == 0);
    mlt_producer_close(cf);
    mlt_producer_close(source);
    mlt_profile_close(sp);
    mlt_profile_close(op);
    return 0;
}

static int lazy_out_of_order_and_repeat(void)
{
    mlt_profile sp = make_profile(25, 1);
    mlt_profile op = make_profile(30, 1);
    struct src_state s = {200, 2, 6, 40, MODE_NORMAL, 0, 0, 0, 0, 0};
    mlt_producer source = make_source(sp, &s);
    mlt_producer cf = mlt_producer_conform(op, source, 200, 300, 2);
    TASK_CHECK(cf != NULL);

    mlt_frame frames[4] = {0};
    int nframe = 0;
    int picks[4] = {3, 0, 2, 1};
    for (int i = 0; i < 4; i++) {
        mlt_producer_seek(cf, picks[i]);
        TASK_CHECK(!mlt_service_get_frame(MLT_PRODUCER_SERVICE(cf), &frames[i], 0));
        nframe++;
    }

    /* Pull audio in reverse order; the source cursor must be restored each time. */
    float saved_first[4];
    for (int i = 3; i >= 0; i--) {
        mlt_position cursor = mlt_producer_position(source);
        void *audio = NULL;
        int count = 0;
        TASK_CHECK(!get_float_audio(frames[i], &audio, 300, 2, &count));
        TASK_CHECK(mlt_producer_position(source) == cursor);
        saved_first[i] = ((float *) audio)[0];
        int j = (int) floor(picks[i] * 25.0 / 30.0);
        TASK_CHECK(get_marker(frames[i]) == 40 + j);
    }

    /* Repeated reads on one frame give identical results and stay lazy-correct. */
    for (int i = 0; i < 4; i++) {
        void *audio = NULL;
        int count = 0;
        TASK_CHECK(!get_float_audio(frames[i], &audio, 300, 2, &count));
        TASK_CHECK(((float *) audio)[0] == saved_first[i]);
        TASK_CHECK(mlt_frame_get_position(frames[i]) == picks[i]);
    }

    /* Explicit spot check of frame 3's conformed window. */
    void *a3 = NULL;
    int n3 = 0;
    TASK_CHECK(!get_float_audio(frames[0], &a3, 300, 2, &n3));
    int64_t start = mlt_audio_calculate_samples_to_position(30.0, 300, 3);
    int64_t total = source_total_samples(25.0, 200, 6);
    for (int k = 0; k < n3; k++)
        for (int c = 0; c < 2; c++) {
            float want = expected_sample(start + k, 200, 300, c, total);
            TASK_CHECK(fabsf(((float *) a3)[k * 2 + c] - want) < 1e-6f);
        }

    for (int i = 0; i < nframe; i++)
        mlt_frame_close(frames[i]);
    mlt_producer_close(cf);
    mlt_producer_close(source);
    mlt_profile_close(sp);
    mlt_profile_close(op);
    TASK_CHECK(s.created == s.destroyed);
    return 0;
}

static int lazy_two_conform_share_source(void)
{
    mlt_profile sp = make_profile(25, 1);
    mlt_profile op30 = make_profile(30, 1);
    mlt_profile op50 = make_profile(50, 1);
    struct src_state s = {200, 2, 8, 40, MODE_NORMAL, 0, 0, 0, 0, 0};
    mlt_producer source = make_source(sp, &s);
    mlt_producer a = mlt_producer_conform(op30, source, 200, 300, 2);
    mlt_producer b = mlt_producer_conform(op50, source, 200, 400, 2);
    TASK_CHECK(a && b);
    TASK_CHECK(mlt_producer_get_length(a) == 10); /* ceil(8*30/25) */
    TASK_CHECK(mlt_producer_get_length(b) == 16); /* ceil(8*50/25) */

    mlt_frame fa = NULL, fb = NULL;
    mlt_producer_seek(a, 1);
    TASK_CHECK(!mlt_service_get_frame(MLT_PRODUCER_SERVICE(a), &fa, 0));
    mlt_producer_seek(b, 2);
    TASK_CHECK(!mlt_service_get_frame(MLT_PRODUCER_SERVICE(b), &fb, 0));

    void *aa = NULL, *ab = NULL;
    int na = 0, nb = 0;
    mlt_position cursor = mlt_producer_position(source);
    TASK_CHECK(!get_float_audio(fa, &aa, 300, 2, &na));
    TASK_CHECK(mlt_producer_position(source) == cursor);
    TASK_CHECK(!get_float_audio(fb, &ab, 400, 2, &nb));
    TASK_CHECK(mlt_producer_position(source) == cursor);

    int64_t total = source_total_samples(25.0, 200, 8);
    int64_t start_a = mlt_audio_calculate_samples_to_position(30.0, 300, 1);
    int64_t start_b = mlt_audio_calculate_samples_to_position(50.0, 400, 2);
    for (int k = 0; k < na; k++)
        for (int c = 0; c < 2; c++)
            TASK_CHECK(fabsf(((float *) aa)[k * 2 + c]
                             - expected_sample(start_a + k, 200, 300, c, total))
                       < 1e-6f);
    for (int k = 0; k < nb; k++)
        for (int c = 0; c < 2; c++)
            TASK_CHECK(fabsf(((float *) ab)[k * 2 + c]
                             - expected_sample(start_b + k, 200, 400, c, total))
                       < 1e-6f);

    mlt_frame_close(fa);
    mlt_frame_close(fb);
    mlt_producer_close(a);
    mlt_producer_close(b);
    mlt_producer_close(source);
    mlt_profile_close(sp);
    mlt_profile_close(op30);
    mlt_profile_close(op50);
    TASK_CHECK(s.created == s.destroyed);
    return 0;
}

static int lazy_close_then_frame_still_readable(void)
{
    mlt_profile sp = make_profile(25, 1);
    mlt_profile op = make_profile(30, 1);
    struct src_state s = {200, 2, 4, 40, MODE_NORMAL, 0, 0, 0, 0, 0};
    mlt_producer source = make_source(sp, &s);
    mlt_producer cf = mlt_producer_conform(op, source, 200, 300, 2);
    TASK_CHECK(cf != NULL);

    mlt_producer_seek(cf, 1);
    mlt_frame f = NULL;
    TASK_CHECK(!mlt_service_get_frame(MLT_PRODUCER_SERVICE(cf), &f, 0));

    /* Materialize one source frame so its lifetime token is outstanding. */
    TASK_CHECK(get_marker(f) == 40); /* floor(1 * 25 / 30) = 0 */
    TASK_CHECK(s.created > 0);

    /* Drop every producer reference; the frame must keep itself alive. */
    mlt_producer_close(cf);
    mlt_producer_close(source);
    TASK_CHECK(s.destroyed < s.created);

    /* The already-fetched image remains readable after producer teardown. */
    TASK_CHECK(get_marker(f) == 40);

    void *audio = NULL;
    int count = 0;
    TASK_CHECK(!get_float_audio(f, &audio, 300, 2, &count));
    TASK_CHECK(count == 10);
    int64_t total = source_total_samples(25.0, 200, 4);
    for (int k = 0; k < count; k++)
        for (int c = 0; c < 2; c++)
            TASK_CHECK(fabsf(((float *) audio)[k * 2 + c]
                             - expected_sample(10 + k, 200, 300, c, total))
                       < 1e-6f);

    mlt_frame_close(f);
    TASK_CHECK(s.created == s.destroyed);
    mlt_profile_close(sp);
    mlt_profile_close(op);
    return 0;
}

static int lazy_audio_failure_and_mismatch(enum fixture_mode mode, int fail_from)
{
    mlt_profile sp = make_profile(25, 1);
    mlt_profile op = make_profile(30, 1);
    struct src_state s = {200, 2, 5, 40, mode, fail_from, 0, 0, 0, 0};
    mlt_producer source = make_source(sp, &s);
    mlt_producer cf = mlt_producer_conform(op, source, 200, 300, 2);
    TASK_CHECK(cf != NULL);

    mlt_producer_seek(cf, 1);
    mlt_frame f = NULL;
    TASK_CHECK(!mlt_service_get_frame(MLT_PRODUCER_SERVICE(cf), &f, 0));

    /* Video still works even when the audio window cannot be produced. */
    TASK_CHECK(get_marker(f) == 40);

    mlt_audio_format fmt = mlt_audio_f32le;
    int rate = 300, ch = 2, n = 0;
    void *buffer = (void *) 0x1;
    TASK_CHECK(mlt_frame_get_audio(f, &buffer, &fmt, &rate, &ch, &n) != 0);
    TASK_CHECK(buffer == NULL);

    /* A repeated read keeps failing and never falls back to silence. */
    void *again = (void *) 0x1;
    TASK_CHECK(mlt_frame_get_audio(f, &again, &fmt, &rate, &ch, &n) != 0);
    TASK_CHECK(again == NULL);
    TASK_CHECK(mlt_properties_get_int(MLT_FRAME_PROPERTIES(f), "audio_failed") == 1);

    mlt_frame_close(f);
    mlt_producer_close(cf);
    mlt_producer_close(source);
    mlt_profile_close(sp);
    mlt_profile_close(op);
    TASK_CHECK(s.created == s.destroyed);
    return 0;
}

static int lazy_audio_failure(void)
{
    return lazy_audio_failure_and_mismatch(MODE_FAIL_AUDIO, 1);
}

static int lazy_format_mismatch(void)
{
    return lazy_audio_failure_and_mismatch(MODE_BAD_FORMAT, 0);
}

static int lazy_rate_mismatch(void)
{
    return lazy_audio_failure_and_mismatch(MODE_BAD_RATE, 0);
}

static int lazy_channels_mismatch(void)
{
    return lazy_audio_failure_and_mismatch(MODE_BAD_CHANNELS, 0);
}

static int lazy_count_mismatch(void)
{
    return lazy_audio_failure_and_mismatch(MODE_BAD_COUNT, 0);
}

static int lazy_null_buffer(void)
{
    return lazy_audio_failure_and_mismatch(MODE_NULL_BUFFER, 0);
}

/* ---- graph group --------------------------------------------------------- */

static int graph_playlist(void)
{
    mlt_profile sp = make_profile(25, 1);
    mlt_profile op = make_profile(30, 1);
    struct src_state s = {200, 2, 6, 40, MODE_NORMAL, 0, 0, 0, 0, 0};
    mlt_producer source = make_source(sp, &s);
    mlt_producer cf = mlt_producer_conform(op, source, 200, 300, 2);
    TASK_CHECK(cf != NULL);

    mlt_playlist pl = mlt_playlist_new(op);
    TASK_CHECK(pl != NULL);
    TASK_CHECK(!mlt_playlist_append(pl, cf));
    TASK_CHECK(mlt_producer_get_length(MLT_PLAYLIST_PRODUCER(pl)) == 8);

    mlt_producer_seek(MLT_PLAYLIST_PRODUCER(pl), 2);
    mlt_frame f = NULL;
    TASK_CHECK(!mlt_service_get_frame(MLT_PLAYLIST_SERVICE(pl), &f, 0));
    TASK_CHECK(mlt_frame_get_position(f) == 2);
    TASK_CHECK(get_marker(f) == 41); /* floor(2 * 25 / 30) = 1 */

    void *audio = NULL;
    int count = 0;
    TASK_CHECK(!get_float_audio(f, &audio, 300, 2, &count));
    int64_t start = mlt_audio_calculate_samples_to_position(30.0, 300, 2);
    int64_t total = source_total_samples(25.0, 200, 6);
    for (int k = 0; k < count; k++)
        for (int c = 0; c < 2; c++)
            TASK_CHECK(fabsf(((float *) audio)[k * 2 + c]
                             - expected_sample(start + k, 200, 300, c, total))
                       < 1e-6f);

    mlt_frame_close(f);
    mlt_playlist_close(pl);
    mlt_producer_close(cf);
    mlt_producer_close(source);
    mlt_profile_close(sp);
    mlt_profile_close(op);
    TASK_CHECK(s.created == s.destroyed);
    return 0;
}

static int graph_two_track_tractor(void)
{
    mlt_profile sp0 = make_profile(25, 1);
    mlt_profile sp1 = make_profile(25, 1);
    mlt_profile op = make_profile(30, 1);
    struct src_state s0 = {200, 2, 5, 40, MODE_NORMAL, 0, 0, 0, 0, 0};
    struct src_state s1 = {200, 2, 5, 70, MODE_NORMAL, 0, 0, 0, 0, 0};
    mlt_producer src0 = make_source(sp0, &s0);
    mlt_producer src1 = make_source(sp1, &s1);
    mlt_producer t0 = mlt_producer_conform(op, src0, 200, 300, 2);
    mlt_producer t1 = mlt_producer_conform(op, src1, 200, 300, 2);
    TASK_CHECK(t0 && t1);

    mlt_tractor tractor = mlt_tractor_new();
    TASK_CHECK(tractor != NULL);
    mlt_service_set_profile(MLT_TRACTOR_SERVICE(tractor), op);
    TASK_CHECK(!mlt_tractor_set_track(tractor, t0, 0));
    TASK_CHECK(!mlt_tractor_set_track(tractor, t1, 1));
    mlt_tractor_refresh(tractor);
    TASK_CHECK(mlt_producer_get_length(MLT_TRACTOR_PRODUCER(tractor))
               == mlt_producer_get_length(t0));

    mlt_producer_seek(MLT_TRACTOR_PRODUCER(tractor), 1);
    mlt_frame f = NULL;
    TASK_CHECK(!mlt_service_get_frame(MLT_TRACTOR_SERVICE(tractor), &f, 0));

    /* The upper track supplies the visible image. */
    TASK_CHECK(get_marker(f) == 70); /* track 1 base 70, material frame 0 */

    void *audio = NULL;
    int count = 0;
    TASK_CHECK(!get_float_audio(f, &audio, 300, 2, &count));
    TASK_CHECK(count == 10);
    int64_t total = source_total_samples(25.0, 200, 5);
    for (int k = 0; k < count; k++)
        for (int c = 0; c < 2; c++)
            TASK_CHECK(fabsf(((float *) audio)[k * 2 + c]
                             - expected_sample(10 + k, 200, 300, c, total))
                       < 1e-6f);

    mlt_frame_close(f);
    mlt_tractor_close(tractor);
    mlt_producer_close(t0);
    mlt_producer_close(t1);
    mlt_producer_close(src0);
    mlt_producer_close(src1);
    mlt_profile_close(sp0);
    mlt_profile_close(sp1);
    mlt_profile_close(op);
    TASK_CHECK(s0.created == s0.destroyed);
    TASK_CHECK(s1.created == s1.destroyed);
    return 0;
}

static int graph_construction_errors(void)
{
    mlt_profile sp = make_profile(25, 1);
    mlt_profile op = make_profile(30, 1);
    mlt_profile bad = make_profile(0, 1);
    struct src_state s = {200, 2, 4, 40, MODE_NORMAL, 0, 0, 0, 0, 0};
    mlt_producer source = make_source(sp, &s);

    TASK_CHECK(mlt_producer_conform(NULL, source, 200, 300, 2) == NULL);
    TASK_CHECK(mlt_producer_conform(op, NULL, 200, 300, 2) == NULL);
    TASK_CHECK(mlt_producer_conform(op, source, 0, 300, 2) == NULL);
    TASK_CHECK(mlt_producer_conform(op, source, 200, -1, 2) == NULL);
    TASK_CHECK(mlt_producer_conform(op, source, 200, 300, 0) == NULL);
    TASK_CHECK(mlt_producer_conform(bad, source, 200, 300, 2) == NULL);

    mlt_producer cut = mlt_producer_cut(source, 0, s.length - 1);
    TASK_CHECK(cut != NULL);
    TASK_CHECK(mlt_producer_conform(op, cut, 200, 300, 2) == NULL);
    mlt_producer_close(cut);

    struct src_state s2 = {200, 2, 4, 40, MODE_NORMAL, 0, 0, 0, 0, 0};
    mlt_producer fast = make_source(sp, &s2);
    mlt_producer_set_speed(fast, 2.0);
    TASK_CHECK(mlt_producer_conform(op, fast, 200, 300, 2) == NULL);
    mlt_producer_close(fast);

    struct src_state s3 = {200, 2, 4, 40, MODE_NORMAL, 0, 0, 0, 0, 0};
    mlt_producer edited = make_source(sp, &s3);
    mlt_producer_set_in_and_out(edited, 1, s3.length - 1);
    TASK_CHECK(mlt_producer_conform(op, edited, 200, 300, 2) == NULL);
    mlt_producer_close(edited);

    struct src_state s4 = {200, 2, 4, 40, MODE_NORMAL, 0, 0, 0, 0, 0};
    mlt_producer empty = make_source(sp, &s4);
    mlt_properties_set_int(MLT_PRODUCER_PROPERTIES(empty), "length", 0);
    TASK_CHECK(mlt_producer_conform(op, empty, 200, 300, 2) == NULL);
    mlt_producer_close(empty);

    /* The source's profile, speed and edit points are never modified. */
    mlt_producer good = mlt_producer_conform(op, source, 200, 300, 2);
    TASK_CHECK(good != NULL);
    mlt_producer_seek(good, 1);
    mlt_frame f = NULL;
    TASK_CHECK(!mlt_service_get_frame(MLT_PRODUCER_SERVICE(good), &f, 0));
    void *audio = NULL;
    int count = 0;
    TASK_CHECK(!get_float_audio(f, &audio, 300, 2, &count));
    mlt_frame_close(f);
    TASK_CHECK(mlt_producer_get_speed(source) == 1.0);
    TASK_CHECK(mlt_producer_get_in(source) == 0);
    TASK_CHECK(mlt_producer_get_out(source) == s.length - 1);
    TASK_CHECK(mlt_producer_get_length(source) == s.length);
    TASK_CHECK(mlt_service_profile(MLT_PRODUCER_SERVICE(source)) == sp);

    mlt_producer_close(good);
    mlt_producer_close(source);
    mlt_profile_close(sp);
    mlt_profile_close(op);
    mlt_profile_close(bad);
    return 0;
}

/* ---- registration -------------------------------------------------------- */

const struct task_case task_cases[] = {
    {"clock", "25_to_30_video_length_and_mapping", clock_25_to_30},
    {"clock", "cross_material_frame_interpolation", clock_window_cross_frame},
    {"clock", "ntsc_24000_over_1001_to_30000_over_1001", clock_ntsc_rates},
    {"clock", "44100_to_48000_resample", clock_44100_to_48000},
    {"clock", "tail_zero_keeps_last_video_frame", clock_tail_zero_and_last_video},
    {"lazy", "construction_decodes_nothing", lazy_construction_decodes_nothing},
    {"lazy", "out_of_order_repeat_and_cursor_restore", lazy_out_of_order_and_repeat},
    {"lazy", "two_conform_producers_share_source", lazy_two_conform_share_source},
    {"lazy", "frame_readable_after_producer_close", lazy_close_then_frame_still_readable},
    {"lazy", "source_audio_failure_is_not_silence", lazy_audio_failure},
    {"lazy", "format_mismatch_rejected", lazy_format_mismatch},
    {"lazy", "rate_mismatch_rejected", lazy_rate_mismatch},
    {"lazy", "channels_mismatch_rejected", lazy_channels_mismatch},
    {"lazy", "sample_count_mismatch_rejected", lazy_count_mismatch},
    {"lazy", "null_buffer_rejected", lazy_null_buffer},
    {"graph", "conform_inside_playlist", graph_playlist},
    {"graph", "conform_on_two_tractor_tracks", graph_two_track_tractor},
    {"graph", "construction_validation_and_source_unchanged", graph_construction_errors},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

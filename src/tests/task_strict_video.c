/**
 * task_strict_video.c -- regression coverage for optional strict-video mode.
 *
 * Exercises the real library through frame, tractor, luma transition and
 * consumer. All sources are tiny in-memory YUV producers; no media files,
 * Qt, FFmpeg or devices are involved.
 */

#include "../../task_support/check.h"
#include "../../task_support/fixture.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------------- */
/* image group                                                               */
/* ------------------------------------------------------------------------- */

static int test_image_callback_failure(void)
{
    struct source_state s = {.y = 80, .fail_at = 0, .code = 73};
    mlt_producer p = fixture_source(fixture_profile(), &s);
    mlt_frame f = NULL;
    TASK_CHECK(mlt_service_get_frame(MLT_PRODUCER_SERVICE(p), &f, 0) == 0 && f);
    mlt_properties props = MLT_FRAME_PROPERTIES(f);
    mlt_properties_set_int(props, "consumer.strict_video", 1);

    uint8_t *image = NULL;
    mlt_image_format format = mlt_image_yuv422;
    int w = 16, h = 8;
    int error = mlt_frame_get_image(f, &image, &format, &w, &h, 0);
    TASK_CHECK(error == 73);
    TASK_CHECK(image == NULL);
    TASK_CHECK(mlt_properties_get_int(props, "video_error") == 73);
    // The lazy stack was consumed once; no retry.
    TASK_CHECK(atomic_load(&s.images) == 1);

    // Re-fetch must return the same error and still leave image NULL.
    image = (uint8_t *) f;
    error = mlt_frame_get_image(f, &image, &format, &w, &h, 0);
    TASK_CHECK(error == 73);
    TASK_CHECK(image == NULL);
    TASK_CHECK(atomic_load(&s.images) == 1);
    // No test card was synthesized over the failure.
    TASK_CHECK(!mlt_properties_get_int(props, "test_image"));

    mlt_frame_close(f);
    mlt_producer_close(p);
    TASK_CHECK(atomic_load(&s.created) == atomic_load(&s.destroyed));
    return 0;
}

/* A get_image callback that reports success but leaves no image. */
static int no_image_callback(mlt_frame frame,
                             uint8_t **image,
                             mlt_image_format *format,
                             int *width,
                             int *height,
                             int writable)
{
    (void) frame;
    (void) writable;
    *image = NULL;
    *format = mlt_image_yuv422;
    *width = 16;
    *height = 8;
    return 0;
}

static int test_image_success_without_image(void)
{
    mlt_profile profile = fixture_profile();
    struct source_state s = {.y = 10, .fail_at = -1};
    mlt_producer p = fixture_source(profile, &s);
    mlt_frame f = NULL;
    TASK_CHECK(mlt_service_get_frame(MLT_PRODUCER_SERVICE(p), &f, 0) == 0 && f);
    mlt_properties props = MLT_FRAME_PROPERTIES(f);
    mlt_properties_set_int(props, "consumer.strict_video", 1);
    // Prepend a callback that claims success without an image.
    mlt_frame_push_get_image(f, no_image_callback);

    uint8_t *image = NULL;
    mlt_image_format format = mlt_image_yuv422;
    int w = 16, h = 8;
    int error = mlt_frame_get_image(f, &image, &format, &w, &h, 0);
    TASK_CHECK(error == 1);
    TASK_CHECK(image == NULL);
    TASK_CHECK(mlt_properties_get_int(props, "video_error") == 1);

    mlt_frame_close(f);
    mlt_producer_close(p);
    mlt_profile_close(profile);
    mlt_factory_close();
    return 0;
}

/* A conversion callback that fails must surface its error in strict mode. */
static int failing_convert(mlt_frame frame,
                           uint8_t **image,
                           mlt_image_format *input,
                           mlt_image_format output)
{
    (void) frame;
    (void) image;
    (void) input;
    (void) output;
    return 91;
}

static int test_image_conversion_failure(void)
{
    struct source_state s = {.y = 60, .fail_at = -1, .code = 0};
    mlt_producer p = fixture_source(fixture_profile(), &s);
    mlt_frame f = NULL;
    TASK_CHECK(mlt_service_get_frame(MLT_PRODUCER_SERVICE(p), &f, 0) == 0 && f);
    mlt_properties props = MLT_FRAME_PROPERTIES(f);
    mlt_properties_set_int(props, "consumer.strict_video", 1);
    mlt_frame_prepend_convert_image(f, failing_convert);

    uint8_t *image = NULL;
    mlt_image_format format = mlt_image_yuv422;
    int w = 16, h = 8;
    // Convert from yuv422 (source) to rgba so the converter is invoked. The
    // conversion chain reports "unhandled" as error 1; strict mode must surface
    // that instead of silently keeping the unconverted image.
    format = mlt_image_rgba;
    int error = mlt_frame_get_image(f, &image, &format, &w, &h, 0);
    TASK_CHECK(error != 0);
    TASK_CHECK(image == NULL);
    TASK_CHECK(mlt_properties_get_int(props, "video_error") == error);

    mlt_frame_close(f);
    mlt_producer_close(p);
    return 0;
}

static int test_image_blank_still_test_card(void)
{
    mlt_profile profile = fixture_profile();
    struct source_state s = {.y = 0, .fail_at = -1};
    mlt_producer p = fixture_source(profile, &s);
    // A frame with no image stack and no image: a timeline gap. Strict mode
    // must still produce a test image instead of treating it as decode failure.
    mlt_frame f = mlt_frame_init(MLT_PRODUCER_SERVICE(p));
    mlt_properties props = MLT_FRAME_PROPERTIES(f);
    mlt_properties_set_int(props, "consumer.strict_video", 1);

    uint8_t *image = NULL;
    mlt_image_format format = mlt_image_yuv422;
    int w = 16, h = 8;
    int error = mlt_frame_get_image(f, &image, &format, &w, &h, 0);
    TASK_CHECK(error == 0);
    TASK_CHECK(image != NULL);
    TASK_CHECK(mlt_properties_get_int(props, "test_image") == 1);
    TASK_CHECK(mlt_properties_get_int(props, "video_error") == 0);

    mlt_frame_close(f);
    mlt_producer_close(p);
    return 0;
}

static int test_image_non_strict_keeps_fallback(void)
{
    struct source_state s = {.y = 80, .fail_at = 0, .code = 73};
    mlt_producer p = fixture_source(fixture_profile(), &s);
    mlt_frame f = NULL;
    TASK_CHECK(mlt_service_get_frame(MLT_PRODUCER_SERVICE(p), &f, 0) == 0 && f);
    // No strict_video set: the classic fallback to a test image must remain.
    uint8_t *image = NULL;
    mlt_image_format format = mlt_image_yuv422;
    int w = 16, h = 8;
    int error = mlt_frame_get_image(f, &image, &format, &w, &h, 0);
    TASK_CHECK(error == 0);
    TASK_CHECK(image != NULL);
    TASK_CHECK(mlt_properties_get_int(MLT_FRAME_PROPERTIES(f), "test_image") == 1);

    mlt_frame_close(f);
    mlt_producer_close(p);
    return 0;
}

/* ------------------------------------------------------------------------- */
/* graph group                                                               */
/* ------------------------------------------------------------------------- */

static int test_graph_normal_mix(void)
{
    mlt_profile profile = fixture_profile();
    struct source_state a = {.y = 40, .fail_at = -1, .code = 73};
    struct source_state b = {.y = 200, .fail_at = -1, .code = 74};
    struct graph g = fixture_graph(profile, &a, &b);
    mlt_frame f = NULL;
    TASK_CHECK(mlt_service_get_frame(MLT_TRACTOR_SERVICE(g.outer), &f, 0) == 0 && f);
    mlt_properties_set_int(MLT_FRAME_PROPERTIES(f), "consumer.strict_video", 1);

    uint8_t *image = NULL;
    mlt_image_format format = mlt_image_yuv422;
    int w = 16, h = 8;
    int error = mlt_frame_get_image(f, &image, &format, &w, &h, 0);
    TASK_CHECK(error == 0);
    TASK_CHECK(image != NULL);
    TASK_CHECK(w == 16 && h == 8 && format == mlt_image_yuv422);
    // The 50/50 dissolve of 40 and 200 is ~120, with neutral chroma.
    TASK_CHECK(image[0] >= 119 && image[0] <= 121);
    TASK_CHECK(image[1] == 128);
    TASK_CHECK(mlt_properties_get_int(MLT_FRAME_PROPERTIES(f), "video_error") == 0);

    mlt_frame_close(f);
    fixture_graph_close(&g);
    TASK_CHECK(atomic_load(&a.created) == atomic_load(&a.destroyed));
    TASK_CHECK(atomic_load(&b.created) == atomic_load(&b.destroyed));
    return 0;
}

static int test_graph_luma_side_failure(int side)
{
    mlt_profile profile = fixture_profile();
    struct source_state a = {.y = 40, .fail_at = side == 0 ? 0 : -1, .code = 73};
    struct source_state b = {.y = 200, .fail_at = side == 1 ? 0 : -1, .code = 74};
    struct graph g = fixture_graph(profile, &a, &b);
    mlt_frame f = NULL;
    TASK_CHECK(mlt_service_get_frame(MLT_TRACTOR_SERVICE(g.outer), &f, 0) == 0 && f);
    mlt_properties_set_int(MLT_FRAME_PROPERTIES(f), "consumer.strict_video", 1);

    uint8_t *image = NULL;
    mlt_image_format format = mlt_image_yuv422;
    int w = 16, h = 8;
    int error = mlt_frame_get_image(f, &image, &format, &w, &h, 0);
    TASK_CHECK(error == (side == 0 ? 73 : 74));
    TASK_CHECK(image == NULL);
    TASK_CHECK(mlt_properties_get_int(MLT_FRAME_PROPERTIES(f), "video_error") == error);
    // The failing source must have been consulted; no blended image is published.
    TASK_CHECK(atomic_load(&a.images) + atomic_load(&b.images) >= 1);

    mlt_frame_close(f);
    fixture_graph_close(&g);
    TASK_CHECK(atomic_load(&a.created) == atomic_load(&a.destroyed));
    TASK_CHECK(atomic_load(&b.created) == atomic_load(&b.destroyed));
    return 0;
}

static int test_graph_luma_a_failure(void)
{
    return test_graph_luma_side_failure(0);
}

static int test_graph_luma_b_failure(void)
{
    return test_graph_luma_side_failure(1);
}

/* Failure must be sticky on the composite frame as well. */
static int test_graph_luma_failure_sticky(void)
{
    mlt_profile profile = fixture_profile();
    struct source_state a = {.y = 40, .fail_at = 0, .code = 73};
    struct source_state b = {.y = 200, .fail_at = -1, .code = 74};
    struct graph g = fixture_graph(profile, &a, &b);
    mlt_frame f = NULL;
    TASK_CHECK(mlt_service_get_frame(MLT_TRACTOR_SERVICE(g.outer), &f, 0) == 0 && f);
    mlt_properties_set_int(MLT_FRAME_PROPERTIES(f), "consumer.strict_video", 1);

    uint8_t *image = NULL;
    mlt_image_format format = mlt_image_yuv422;
    int w = 16, h = 8;
    TASK_CHECK(mlt_frame_get_image(f, &image, &format, &w, &h, 0) == 73);
    image = (uint8_t *) f;
    TASK_CHECK(mlt_frame_get_image(f, &image, &format, &w, &h, 0) == 73);
    TASK_CHECK(image == NULL);
    TASK_CHECK(atomic_load(&a.images) == 1);

    mlt_frame_close(f);
    fixture_graph_close(&g);
    return 0;
}

/* ------------------------------------------------------------------------- */
/* export group                                                              */
/* ------------------------------------------------------------------------- */

struct error_event {
    int count;
    int valid;
    int offthread;
    int position;
    int code;
    int consumer_code;
    int consumer_position;
    pthread_t caller;
};

static void on_video_error(mlt_properties props, void *opaque, mlt_event_data data)
{
    struct error_event *ev = opaque;
    ev->count++;
    if (!pthread_equal(pthread_self(), ev->caller))
        ev->offthread++;
    mlt_frame f = mlt_event_data_to_frame(data);
    if (!f) {
        ev->valid = 0;
        return;
    }
    ev->valid = 1;
    ev->position = (int) mlt_frame_get_position(f);
    ev->code = mlt_properties_get_int(MLT_FRAME_PROPERTIES(f), "video_error");
    ev->consumer_code = mlt_properties_get_int(props, "video_error");
    ev->consumer_position = (int) mlt_properties_get_position(props, "video_error_position");
    // Retaining the frame must be safe through the event callback.
    mlt_properties_inc_ref(MLT_FRAME_PROPERTIES(f));
    mlt_frame_close(f);
}

static void collect_events(mlt_consumer c, struct error_event *ev)
{
    mlt_properties props = MLT_CONSUMER_PROPERTIES(c);
    ev->caller = pthread_self();
    mlt_events_register(props, "consumer-video-error");
    mlt_events_listen(props, ev, "consumer-video-error", (mlt_listener) on_video_error);
}

/* A producer whose per-position image fetch can be gated, so a test can force
 * two parallel workers to finish out of program order deterministically. */
struct gate_source {
    pthread_mutex_t mutex;
    pthread_cond_t cond;
    int allowed[64];
    int started[64];
    int failed[64];
    int fail_at;
    int code;
    int y;
    atomic_int created;
    atomic_int destroyed;
};

struct gate_token {
    struct gate_source *gate;
};

static void gate_token_release(void *opaque)
{
    struct gate_token *token = opaque;
    atomic_fetch_add(&token->gate->destroyed, 1);
    free(token);
}

static int gated_image(mlt_frame frame,
                       uint8_t **image,
                       mlt_image_format *format,
                       int *width,
                       int *height,
                       int writable)
{
    (void) writable;
    struct gate_source *g = mlt_properties_get_data(MLT_FRAME_PROPERTIES(frame),
                                                   "gate.state",
                                                   NULL);
    int pos = (int) mlt_frame_get_position(frame);
    if (pos < 0 || pos >= 64) {
        *image = NULL;
        return 71;
    }

    pthread_mutex_lock(&g->mutex);
    g->started[pos]++;
    pthread_cond_broadcast(&g->cond);
    while (!g->allowed[pos])
        pthread_cond_wait(&g->cond, &g->mutex);
    int fail = pos == g->fail_at;
    int code = g->code;
    int y = g->y;
    pthread_mutex_unlock(&g->mutex);

    if (fail) {
        pthread_mutex_lock(&g->mutex);
        g->failed[pos] = 1;
        pthread_cond_broadcast(&g->cond);
        pthread_mutex_unlock(&g->mutex);
        *image = NULL;
        return code;
    }

    *width = 16;
    *height = 8;
    *format = mlt_image_yuv422;
    *image = mlt_pool_alloc(16 * 8 * 2);
    for (int i = 0; i < 16 * 8 * 2; i += 2) {
        (*image)[i] = y;
        (*image)[i + 1] = 128;
    }
    mlt_frame_set_image(frame, *image, 16 * 8 * 2, mlt_pool_release);
    return 0;
}

static int gated_frame(mlt_producer producer, mlt_frame *frame, int index)
{
    (void) index;
    struct gate_source *g = mlt_properties_get_data(MLT_PRODUCER_PROPERTIES(producer),
                                                    "gate.state",
                                                    NULL);
    *frame = mlt_frame_init(MLT_PRODUCER_SERVICE(producer));
    mlt_position pos = mlt_producer_position(producer);
    mlt_frame_set_position(*frame, pos);
    mlt_properties props = MLT_FRAME_PROPERTIES(*frame);
    mlt_properties_set_data(props, "gate.state", g, 0, NULL, NULL);
    struct gate_token *token = malloc(sizeof(*token));
    token->gate = g;
    mlt_properties_set_data(props, "gate.token", token, 0, gate_token_release, NULL);
    atomic_fetch_add(&g->created, 1);
    mlt_frame_push_get_image(*frame, gated_image);
    mlt_producer_prepare_next(producer);
    return 0;
}

static mlt_producer gated_source(mlt_profile profile, struct gate_source *g)
{
    mlt_producer p = mlt_producer_new(profile);
    pthread_mutex_init(&g->mutex, NULL);
    pthread_cond_init(&g->cond, NULL);
    p->get_frame = gated_frame;
    mlt_properties props = MLT_PRODUCER_PROPERTIES(p);
    mlt_properties_set_data(props, "gate.state", g, 0, NULL, NULL);
    mlt_properties_set_position(props, "length", 1000);
    mlt_producer_set_in_and_out(p, 0, 999);
    mlt_producer_set_speed(p, 1);
    return p;
}

struct release_arg {
    struct gate_source *gate;
    int position;
};

static void *release_after_failure(void *arg)
{
    struct release_arg *release = arg;
    struct gate_source *g = release->gate;
    pthread_mutex_lock(&g->mutex);
    // Wait until the later frame has failed and the earlier frame is in flight,
    // proving the later worker completed first.
    while (!(g->failed[release->position + 1] && g->started[release->position]))
        pthread_cond_wait(&g->cond, &g->mutex);
    g->allowed[release->position] = 1;
    pthread_cond_broadcast(&g->cond);
    pthread_mutex_unlock(&g->mutex);
    return NULL;
}

/* Two workers: frame 2 fails while frame 1 is still gated. Delivery must still
 * produce the prefix 0,1 before reporting the failure at 2. */
static int test_export_out_of_order(void)
{
    mlt_profile profile = fixture_profile();
    struct gate_source g = {.fail_at = 2, .code = 74, .y = 90};
    // Frame 0 renders immediately; frame 2 (the failure) is also free so it can
    // fail in a second worker while frame 1 is still gated.
    g.allowed[0] = 1;
    g.allowed[2] = 1;
    mlt_producer p = gated_source(profile, &g);
    mlt_consumer c = fixture_consumer(profile, p, -2, 1);
    struct error_event ev = {0};
    collect_events(c, &ev);

    TASK_CHECK(mlt_consumer_start(c) == 0);

    // Frame 0 should be deliverable while frame 1 is still gated.
    mlt_frame f = mlt_consumer_rt_frame(c);
    TASK_CHECK(f != NULL);
    TASK_CHECK(mlt_frame_get_position(f) == 0);
    TASK_CHECK(mlt_properties_get_int(MLT_FRAME_PROPERTIES(f), "rendered") == 1);
    mlt_frame_close(f);

    // Release frame 1 only after frame 2 has already failed in another worker.
    struct release_arg release = {.gate = &g, .position = 1};
    pthread_t helper;
    TASK_CHECK(pthread_create(&helper, NULL,
                              release_after_failure, &release) == 0);

    // This call must block until frame 1 finishes, then deliver it (not the
    // later failure).
    f = mlt_consumer_rt_frame(c);
    TASK_CHECK(f != NULL);
    TASK_CHECK(mlt_frame_get_position(f) == 1);
    TASK_CHECK(mlt_properties_get_int(MLT_FRAME_PROPERTIES(f), "rendered") == 1);
    mlt_frame_close(f);
    pthread_join(helper, NULL);

    // Now the failure at 2 is reported once, on this thread.
    TASK_CHECK(mlt_consumer_rt_frame(c) == NULL);
    TASK_CHECK(ev.count == 1);
    TASK_CHECK(ev.offthread == 0);
    TASK_CHECK(ev.position == 2);
    TASK_CHECK(ev.code == 74);
    TASK_CHECK(ev.consumer_position == 2);
    // Nothing may be delivered after the failed frame.
    TASK_CHECK(mlt_consumer_rt_frame(c) == NULL);

    TASK_CHECK(mlt_consumer_stop(c) == 0);
    mlt_consumer_close(c);
    mlt_producer_close(p);
    TASK_CHECK(atomic_load(&g.created) == atomic_load(&g.destroyed));
    return 0;
}

static int test_export_failure_and_restart(int mode)
{
    mlt_profile profile = fixture_profile();
    struct source_state a = {.y = 40, .fail_at = -1, .code = 73};
    struct source_state b = {.y = 200, .fail_at = 2, .code = 74};
    struct graph g = fixture_graph(profile, &a, &b);
    mlt_consumer c = fixture_consumer(profile, MLT_TRACTOR_PRODUCER(g.outer), mode, 1);
    struct error_event ev = {0};
    collect_events(c, &ev);

    TASK_CHECK(mlt_consumer_start(c) == 0);
    for (int n = 0; n < 2; n++) {
        mlt_frame f = mlt_consumer_rt_frame(c);
        TASK_CHECK(f != NULL);
        TASK_CHECK(mlt_frame_get_position(f) == n);
        TASK_CHECK(mlt_properties_get_int(MLT_FRAME_PROPERTIES(f), "rendered") == 1);
        TASK_CHECK(mlt_properties_get_data(MLT_FRAME_PROPERTIES(f), "image", NULL) != NULL);
        mlt_frame_close(f);
    }
    // The failed frame and everything after it must not be delivered.
    TASK_CHECK(mlt_consumer_rt_frame(c) == NULL);
    TASK_CHECK(mlt_consumer_rt_frame(c) == NULL);

    TASK_CHECK(ev.count == 1);
    TASK_CHECK(ev.valid != 0);
    TASK_CHECK(ev.offthread == 0);
    TASK_CHECK(ev.position == 2);
    TASK_CHECK(ev.code == 74);
    TASK_CHECK(ev.consumer_code == 74);
    TASK_CHECK(ev.consumer_position == 2);

    TASK_CHECK(mlt_consumer_stop(c) == 0);
    TASK_CHECK(atomic_load(&a.created) == atomic_load(&a.destroyed));
    TASK_CHECK(atomic_load(&b.created) == atomic_load(&b.destroyed));

    // The previous run's error state remains visible after stop...
    TASK_CHECK(mlt_properties_get_int(MLT_CONSUMER_PROPERTIES(c), "video_error") == 74);
    // ...and a restart clears it.
    TASK_CHECK(mlt_consumer_start(c) == 0);
    TASK_CHECK(mlt_properties_get_int(MLT_CONSUMER_PROPERTIES(c), "video_error") == 0);
    // The producer advanced past the failed frame while the consumer stopped
    // reading ahead, so the new run continues with freshly rendered frames.
    mlt_frame f = mlt_consumer_rt_frame(c);
    TASK_CHECK(f != NULL);
    TASK_CHECK(mlt_properties_get_int(MLT_FRAME_PROPERTIES(f), "rendered") == 1);
    mlt_frame_close(f);
    mlt_consumer_stop(c);
    mlt_consumer_close(c);
    fixture_graph_close(&g);
    return 0;
}

static int test_export_mode_sync(void)
{
    return test_export_failure_and_restart(0);
}

static int test_export_mode_prefetch(void)
{
    return test_export_failure_and_restart(-1);
}

static int test_export_mode_worker(void)
{
    return test_export_failure_and_restart(-2);
}

/* After a failure only NULL is delivered until stop/start. */
static int test_export_null_after_failure(void)
{
    mlt_profile profile = fixture_profile();
    struct source_state a = {.y = 40, .fail_at = -1, .code = 73};
    struct source_state b = {.y = 200, .fail_at = 1, .code = 75};
    struct graph g = fixture_graph(profile, &a, &b);
    mlt_consumer c = fixture_consumer(profile, MLT_TRACTOR_PRODUCER(g.outer), -1, 1);
    struct error_event ev = {0};
    collect_events(c, &ev);

    TASK_CHECK(mlt_consumer_start(c) == 0);
    mlt_frame f = mlt_consumer_rt_frame(c);
    TASK_CHECK(f && mlt_frame_get_position(f) == 0);
    mlt_frame_close(f);

    for (int i = 0; i < 4; i++)
        TASK_CHECK(mlt_consumer_rt_frame(c) == NULL);
    TASK_CHECK(ev.count == 1);
    TASK_CHECK(ev.position == 1);
    TASK_CHECK(ev.consumer_position == 1);

    mlt_consumer_stop(c);
    mlt_consumer_close(c);
    fixture_graph_close(&g);
    return 0;
}

/* video_off must not run strict video fetching at all. */
static int test_export_video_off(void)
{
    mlt_profile profile = fixture_profile();
    struct source_state s = {.y = 80, .fail_at = 0, .code = 73};
    mlt_producer p = fixture_source(profile, &s);
    mlt_consumer c = fixture_consumer(profile, p, 0, 1);
    mlt_properties_set_int(MLT_CONSUMER_PROPERTIES(c), "video_off", 1);
    struct error_event ev = {0};
    collect_events(c, &ev);

    TASK_CHECK(mlt_consumer_start(c) == 0);
    for (int n = 0; n < 3; n++) {
        mlt_frame f = mlt_consumer_rt_frame(c);
        TASK_CHECK(f != NULL);
        TASK_CHECK(mlt_frame_get_position(f) == n);
        mlt_frame_close(f);
    }
    TASK_CHECK(ev.count == 0);
    TASK_CHECK(atomic_load(&s.images) == 0);

    mlt_consumer_stop(c);
    mlt_consumer_close(c);
    mlt_producer_close(p);
    return 0;
}

/* Non-strict export still delivers the failed frame with a test image. */
static int test_export_non_strict(void)
{
    mlt_profile profile = fixture_profile();
    struct source_state s = {.y = 80, .fail_at = 1, .code = 73};
    mlt_producer p = fixture_source(profile, &s);
    mlt_consumer c = fixture_consumer(profile, p, 0, 0);
    struct error_event ev = {0};
    collect_events(c, &ev);

    TASK_CHECK(mlt_consumer_start(c) == 0);
    for (int n = 0; n < 3; n++) {
        mlt_frame f = mlt_consumer_rt_frame(c);
        TASK_CHECK(f != NULL);
        TASK_CHECK(mlt_frame_get_position(f) == n);
        mlt_frame_close(f);
    }
    TASK_CHECK(ev.count == 0);
    TASK_CHECK(mlt_properties_get_int(MLT_CONSUMER_PROPERTIES(c), "video_error") == 0);

    mlt_consumer_stop(c);
    mlt_consumer_close(c);
    mlt_producer_close(p);
    return 0;
}

/* Verify ownership is balanced across a strict run that fails. */
static int test_export_frame_lifetime(void)
{
    mlt_profile profile = fixture_profile();
    struct source_state a = {.y = 40, .fail_at = -1, .code = 73};
    struct source_state b = {.y = 200, .fail_at = 2, .code = 74};
    struct graph g = fixture_graph(profile, &a, &b);
    mlt_consumer c = fixture_consumer(profile, MLT_TRACTOR_PRODUCER(g.outer), -2, 1);
    struct error_event ev = {0};
    collect_events(c, &ev);

    TASK_CHECK(mlt_consumer_start(c) == 0);
    for (;;) {
        mlt_frame f = mlt_consumer_rt_frame(c);
        if (!f)
            break;
        mlt_frame_close(f);
    }
    TASK_CHECK(ev.count == 1);
    TASK_CHECK(mlt_consumer_stop(c) == 0);
    mlt_consumer_close(c);
    fixture_graph_close(&g);
    TASK_CHECK(atomic_load(&a.created) == atomic_load(&a.destroyed));
    TASK_CHECK(atomic_load(&b.created) == atomic_load(&b.destroyed));
    return 0;
}

/* ------------------------------------------------------------------------- */
/* registration                                                              */
/* ------------------------------------------------------------------------- */

const struct task_case task_cases[] = {
    {"image", "callback_failure", test_image_callback_failure},
    {"image", "success_without_image", test_image_success_without_image},
    {"image", "conversion_failure", test_image_conversion_failure},
    {"image", "blank_test_card", test_image_blank_still_test_card},
    {"image", "non_strict_fallback", test_image_non_strict_keeps_fallback},
    {"graph", "normal_mix", test_graph_normal_mix},
    {"graph", "luma_a_failure", test_graph_luma_a_failure},
    {"graph", "luma_b_failure", test_graph_luma_b_failure},
    {"graph", "luma_failure_sticky", test_graph_luma_failure_sticky},
    {"export", "mode_sync", test_export_mode_sync},
    {"export", "mode_prefetch", test_export_mode_prefetch},
    {"export", "mode_worker", test_export_mode_worker},
    {"export", "out_of_order", test_export_out_of_order},
    {"export", "null_after_failure", test_export_null_after_failure},
    {"export", "video_off", test_export_video_off},
    {"export", "non_strict", test_export_non_strict},
    {"export", "frame_lifetime", test_export_frame_lifetime},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

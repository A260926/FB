/**
 * \file mlt_conform.c
 * \brief same-clock frame rate and sample rate conforming producer
 *
 * Copyright (C) 2026 Meltytech, LLC
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 */

#include "mlt_conform.h"

#include "mlt_audio.h"
#include "mlt_frame.h"
#include "mlt_profile.h"

#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Largest block mlt_pool can hand back; anything bigger must be refused. */
#define CONFORM_MAX_AUDIO_BYTES (1 << 30)

/** Per-producer state. Lives exactly as long as the conform producer. */
typedef struct
{
    mlt_producer source; /**< referenced source producer */
    mlt_profile profile; /**< owned copy of the output profile */
    double source_fps;
    double output_fps;
    int source_audio_rate;
    int output_audio_rate;
    int channels;
    int64_t source_length; /**< number of material frames */
    int64_t output_length; /**< number of output frames */
} conform_state;

/** A material frame fetched lazily and held by an in-flight output frame. */
typedef struct
{
    int64_t position;
    mlt_frame frame;
} conform_source_frame;

/** Everything an output frame needs to render images and audio on demand.
 *
 * The job holds its own reference on the source and its own fetched frames,
 * so it stays usable after the conform producer and the caller's source
 * reference have both been closed.
 */
typedef struct
{
    mlt_producer source;
    double source_fps;
    double output_fps;
    int source_audio_rate;
    int output_audio_rate;
    int channels;
    int64_t source_length;
    int64_t output_position;
    int failed; /**< a hard audio error already occurred on this frame */

    conform_source_frame *frames;
    int frame_count;
} conform_job;

static void conform_job_close(void *arg)
{
    conform_job *job = arg;
    if (!job)
        return;
    for (int i = 0; i < job->frame_count; i++)
        mlt_frame_close(job->frames[i].frame);
    free(job->frames);
    mlt_producer_close(job->source);
    free(job);
}

/** Cumulative source PCM samples (per channel) before material frame j. */
static int64_t source_boundary(const conform_job *job, int64_t j)
{
    return mlt_audio_calculate_samples_to_position(job->source_fps, job->source_audio_rate, j);
}

/** Cumulative output PCM samples (per channel) before output frame n. */
static int64_t output_boundary(const conform_job *job, int64_t n)
{
    return mlt_audio_calculate_samples_to_position(job->output_fps, job->output_audio_rate, n);
}

/** Locate the material frame whose rounded sample window contains index.
 * Boundaries are non-decreasing, so a binary search over cumulative positions
 * works even when a material frame rounds to zero samples. Indices at or past
 * the material end clamp to the final frame; those samples render as zero. */
static int64_t frame_owning_index(conform_job *job, int64_t index)
{
    if (index < 0)
        return 0;
    int64_t lo = 0;
    int64_t hi = job->source_length;
    while (lo < hi) {
        int64_t mid = lo + (hi - lo + 1) / 2;
        if (source_boundary(job, mid) <= index)
            lo = mid;
        else
            hi = mid - 1;
    }
    if (lo >= job->source_length)
        lo = job->source_length - 1;
    return lo;
}

/** Fetch material frame j, restoring the source play position afterwards. */
static mlt_frame fetch_source_frame(conform_job *job, int64_t j)
{
    for (int i = 0; i < job->frame_count; i++)
        if (job->frames[i].position == j)
            return job->frames[i].frame;

    mlt_position saved = mlt_producer_position(job->source);
    mlt_producer_seek(job->source, (mlt_position) j);

    mlt_frame frame = NULL;
    mlt_service_get_frame(MLT_PRODUCER_SERVICE(job->source), &frame, 0);

    mlt_producer_seek(job->source, saved);

    if (!frame)
        return NULL;

    conform_source_frame *grown
        = realloc(job->frames, (job->frame_count + 1) * sizeof(conform_source_frame));
    if (!grown) {
        mlt_frame_close(frame);
        return NULL;
    }
    job->frames = grown;
    job->frames[job->frame_count].position = j;
    job->frames[job->frame_count].frame = frame;
    job->frame_count++;
    return frame;
}

/** Find the already-fetched material frame owning absolute source sample idx. */
static mlt_frame frame_for_sample(conform_job *job, int64_t idx, int64_t *local_index)
{
    int64_t wanted = frame_owning_index(job, idx);
    for (int i = 0; i < job->frame_count; i++) {
        if (job->frames[i].position == wanted) {
            *local_index = idx - source_boundary(job, wanted);
            return job->frames[i].frame;
        }
    }
    return NULL;
}

/** Read one interleaved source sample; samples past the material end are zero. */
static float source_sample(conform_job *job, int64_t index, int channel)
{
    int64_t total = source_boundary(job, job->source_length);
    if (index < 0 || index >= total)
        return 0.0f;

    int64_t local = 0;
    mlt_frame frame = frame_for_sample(job, index, &local);
    if (!frame)
        return 0.0f;

    mlt_properties props = MLT_FRAME_PROPERTIES(frame);
    float *buffer = mlt_properties_get_data(props, "audio", NULL);
    if (!buffer)
        return 0.0f;
    return buffer[local * job->channels + channel];
}

static conform_job *job_of_frame(mlt_frame frame)
{
    return mlt_properties_get_data(MLT_FRAME_PROPERTIES(frame), "conform.job", NULL);
}

static int conform_get_image(mlt_frame frame,
                             uint8_t **buffer,
                             mlt_image_format *format,
                             int *width,
                             int *height,
                             int writable)
{
    conform_job *job = job_of_frame(frame);
    if (!job)
        return 1;

    // Output frame n shows material frame floor(n * source_fps / output_fps).
    int64_t j = (int64_t) floor((double) job->output_position * job->source_fps
                                / job->output_fps);
    if (j < 0)
        j = 0;
    if (j >= job->source_length)
        j = job->source_length - 1;

    mlt_frame source_frame = fetch_source_frame(job, j);
    if (!source_frame)
        return 1;

    int error = mlt_frame_get_image(source_frame, buffer, format, width, height, writable);
    if (!error && buffer && *buffer) {
        // Share without taking ownership: the job keeps the source frame alive.
        mlt_frame_set_image(frame, *buffer, 0, NULL);
    }
    return error;
}

/** Pull and validate the PCM of one material frame window. */
static int request_source_audio(conform_job *job, int64_t j)
{
    mlt_frame frame = fetch_source_frame(job, j);
    if (!frame)
        return 1;

    int64_t start = source_boundary(job, j);
    int64_t end = source_boundary(job, j + 1);
    int expected = (int) (end - start);

    void *buffer = NULL;
    mlt_audio_format format = mlt_audio_f32le;
    int frequency = job->source_audio_rate;
    int channels = job->channels;
    int samples = expected;

    int error = mlt_frame_get_audio(frame,
                                    &buffer,
                                    &format,
                                    &frequency,
                                    &channels,
                                    &samples);
    if (error || !buffer || format != mlt_audio_f32le || frequency != job->source_audio_rate
        || channels != job->channels || samples != expected)
        return 1;

    return 0;
}

static int conform_get_audio(mlt_frame frame,
                             void **buffer,
                             mlt_audio_format *format,
                             int *frequency,
                             int *channels,
                             int *samples)
{
    (void) samples; // The requested count never changes the conformed window.
    conform_job *job = job_of_frame(frame);
    if (!job) {
        *buffer = NULL;
        return 1;
    }

    if (job->failed) {
        *buffer = NULL;
        return 1;
    }

    int64_t out_start = output_boundary(job, job->output_position);
    int64_t out_end = output_boundary(job, job->output_position + 1);
    int64_t count = out_end - out_start;
    if (count < 0) {
        job->failed = 1;
        *buffer = NULL;
        return 1;
    }

    // A frame can round to zero samples at very low output rates. Publish an
    // empty, valid window instead of driving the source pointlessly.
    if (count == 0) {
        float *empty = mlt_pool_alloc(sizeof(float));
        if (!empty) {
            job->failed = 1;
            *buffer = NULL;
            return 1;
        }
        mlt_frame_set_audio(frame, empty, mlt_audio_f32le, 0, mlt_pool_release);
        *buffer = empty;
        *format = mlt_audio_f32le;
        *frequency = job->output_audio_rate;
        *channels = job->channels;
        *samples = 0;
        return 0;
    }

    int64_t byte_size_64 = count * (int64_t) job->channels * (int64_t) sizeof(float);
    if (byte_size_64 > CONFORM_MAX_AUDIO_BYTES || byte_size_64 > INT_MAX) {
        job->failed = 1;
        *buffer = NULL;
        return 1;
    }

    // Left interpolation neighbor of the first output sample and right
    // interpolation neighbor of the last one bound the material frames needed.
    double first_position = (double) out_start * job->source_audio_rate
                            / job->output_audio_rate;
    double last_position = (double) (out_end - 1) * job->source_audio_rate
                           / job->output_audio_rate;
    int64_t first_index = (int64_t) floor(first_position);
    int64_t last_index = (int64_t) floor(last_position) + 1;
    int64_t j_first = frame_owning_index(job, first_index);
    int64_t j_last = frame_owning_index(job, last_index);

    // Fetch every material frame in the range before producing any PCM so a
    // failure never publishes a partial buffer.
    for (int64_t f = j_first; f <= j_last; f++) {
        if (request_source_audio(job, f)) {
            job->failed = 1;
            *buffer = NULL;
            return 1;
        }
    }

    int byte_size = (int) byte_size_64;
    float *output = mlt_pool_alloc(byte_size);
    if (!output) {
        job->failed = 1;
        *buffer = NULL;
        return 1;
    }

    // Linear resampling against the global output sample index. Fractional
    // phase carries across material frame boundaries; out-of-range neighbors
    // and anything past the exact material length are zero.
    for (int64_t k = 0; k < count; k++) {
        int64_t global = out_start + k;
        double position = (double) global * job->source_audio_rate
                          / job->output_audio_rate;
        int64_t i0 = (int64_t) floor(position);
        double fraction = position - (double) i0;
        for (int c = 0; c < job->channels; c++) {
            float v0 = source_sample(job, i0, c);
            float v1 = source_sample(job, i0 + 1, c);
            output[k * job->channels + c] = (float) (v0 * (1.0 - fraction)
                                                      + v1 * fraction);
        }
    }

    mlt_frame_set_audio(frame, output, mlt_audio_f32le, byte_size, mlt_pool_release);
    *buffer = output;
    *format = mlt_audio_f32le;
    *frequency = job->output_audio_rate;
    *channels = job->channels;
    *samples = (int) count;
    return 0;
}

static int conform_get_frame(mlt_producer producer, mlt_frame_ptr frame, int index)
{
    (void) index;
    conform_state *state = producer->child;
    mlt_position position = mlt_producer_position(producer);

    mlt_frame output = mlt_frame_init(MLT_PRODUCER_SERVICE(producer));
    if (!output)
        return 1;
    mlt_frame_set_position(output, position);

    conform_job *job = calloc(1, sizeof(conform_job));
    if (!job) {
        mlt_frame_close(output);
        return 1;
    }

    // The frame takes its own source reference and parameter snapshot so it
    // remains independent of the producer's lifetime.
    mlt_properties_inc_ref(MLT_PRODUCER_PROPERTIES(state->source));
    job->source = state->source;
    job->source_fps = state->source_fps;
    job->output_fps = state->output_fps;
    job->source_audio_rate = state->source_audio_rate;
    job->output_audio_rate = state->output_audio_rate;
    job->channels = state->channels;
    job->source_length = state->source_length;
    job->output_position = position;

    mlt_properties_set_data(MLT_FRAME_PROPERTIES(output),
                            "conform.job",
                            job,
                            0,
                            conform_job_close,
                            NULL);

    // Callbacks reach the job through the frame properties, so the same job
    // can serve repeated, out-of-order image and audio requests.
    mlt_frame_push_audio(output, conform_get_audio);
    mlt_frame_push_get_image(output, conform_get_image);

    mlt_producer_prepare_next(producer);
    *frame = output;
    return 0;
}

/** Copy a profile without assuming its description is non-NULL. */
static mlt_profile conform_profile_clone(mlt_profile profile)
{
    mlt_profile clone = calloc(1, sizeof(struct mlt_profile_s));
    if (clone) {
        memcpy(clone, profile, sizeof(struct mlt_profile_s));
        clone->description = profile->description ? strdup(profile->description) : NULL;
    }
    return clone;
}

static void conform_close(mlt_producer producer)
{
    conform_state *state = producer->child;
    if (state) {
        mlt_producer_close(state->source);
        mlt_profile_close(state->profile);
        free(state);
    }
    producer->child = NULL;
    producer->close = NULL;
    mlt_producer_close(producer);
    free(producer);
}

mlt_producer mlt_producer_conform(mlt_profile output_profile,
                                  mlt_producer source,
                                  int source_audio_rate,
                                  int output_audio_rate,
                                  int channels)
{
    if (!output_profile || !source)
        return NULL;
    if (output_profile->frame_rate_num <= 0 || output_profile->frame_rate_den <= 0)
        return NULL;
    if (source_audio_rate <= 0 || output_audio_rate <= 0 || channels <= 0)
        return NULL;

    mlt_profile source_profile = mlt_service_profile(MLT_PRODUCER_SERVICE(source));
    if (!source_profile || source_profile->frame_rate_num <= 0
        || source_profile->frame_rate_den <= 0)
        return NULL;

    if (mlt_producer_is_cut(source))
        return NULL;
    if (mlt_producer_get_speed(source) != 1.0)
        return NULL;

    int64_t source_length = mlt_producer_get_length(source);
    if (source_length <= 0)
        return NULL;
    if (mlt_producer_get_in(source) != 0
        || mlt_producer_get_out(source) != source_length - 1)
        return NULL;

    double source_fps = mlt_profile_fps(source_profile);
    double output_fps = mlt_profile_fps(output_profile);
    if (!(source_fps > 0.0) || !(output_fps > 0.0))
        return NULL;

    // Output length = ceil(source_frames * output_fps / source_fps), computed
    // exactly on the rational frame rates with overflow checks.
    __int128 numerator = (__int128) source_length * output_profile->frame_rate_num
                         * source_profile->frame_rate_den;
    __int128 denominator = (__int128) output_profile->frame_rate_den
                           * source_profile->frame_rate_num;
    if (denominator <= 0 || numerator <= 0)
        return NULL;
    __int128 exact = numerator / denominator;
    int64_t output_length = (int64_t) exact + (numerator % denominator != 0);
    if (output_length <= 0 || output_length > INT32_MAX)
        return NULL;

    // Reject lengths and sample windows that could not be represented safely
    // in frame positions, an int-sized PCM allocation, or the memory pool.
    int64_t source_total
        = mlt_audio_calculate_samples_to_position(source_fps, source_audio_rate, source_length);
    int64_t output_total
        = mlt_audio_calculate_samples_to_position(output_fps, output_audio_rate, output_length);
    int64_t stride = (int64_t) channels * (int64_t) sizeof(float);
    if (source_total < 0 || output_total < 0 || stride <= 0)
        return NULL;
    if (source_total > CONFORM_MAX_AUDIO_BYTES / stride
        || output_total > CONFORM_MAX_AUDIO_BYTES / stride)
        return NULL;

    mlt_profile profile_copy = conform_profile_clone(output_profile);
    if (!profile_copy)
        return NULL;

    mlt_producer producer = mlt_producer_new(profile_copy);
    if (!producer) {
        mlt_profile_close(profile_copy);
        return NULL;
    }

    conform_state *state = calloc(1, sizeof(conform_state));
    if (!state) {
        mlt_producer_close(producer);
        mlt_profile_close(profile_copy);
        return NULL;
    }

    mlt_properties_inc_ref(MLT_PRODUCER_PROPERTIES(source));
    state->source = source;
    state->profile = profile_copy;
    state->source_fps = source_fps;
    state->output_fps = output_fps;
    state->source_audio_rate = source_audio_rate;
    state->output_audio_rate = output_audio_rate;
    state->channels = channels;
    state->source_length = source_length;
    state->output_length = output_length;

    producer->child = state;
    producer->get_frame = conform_get_frame;
    producer->close = (mlt_destructor) conform_close;

    mlt_properties properties = MLT_PRODUCER_PROPERTIES(producer);
    mlt_properties_set(properties, "resource", "<conform>");
    mlt_properties_set_position(properties, "length", (mlt_position) output_length);
    mlt_producer_set_in_and_out(producer, 0, (mlt_position) output_length - 1);
    mlt_producer_set_speed(producer, 1.0);
    mlt_producer_seek(producer, 0);

    return producer;
}

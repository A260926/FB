/*
 * conform_render.c -- render a conformed stereo clip to a PCM16 WAV file
 *
 * Generates an in-memory stereo source with plain MLT producer callbacks,
 * re-times it with mlt_producer_conform() to a different frame and sample
 * rate, and writes a short 16-bit stereo WAV to the path given on the command
 * line. No sound card, FFmpeg, or plugin module is involved.
 */

#include <framework/mlt.h>

#include <inttypes.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define SOURCE_FPS_NUM 25
#define SOURCE_FPS_DEN 1
#define OUTPUT_FPS_NUM 30
#define OUTPUT_FPS_DEN 1
#define SOURCE_RATE 200
#define OUTPUT_RATE 300
#define CHANNELS 2
#define SOURCE_FRAMES 6

struct render_state
{
    int rate;
    int channels;
    int length;
};

static int render_get_audio(mlt_frame frame,
                            void **data,
                            mlt_audio_format *format,
                            int *frequency,
                            int *channels,
                            int *samples)
{
    mlt_properties props = MLT_FRAME_PROPERTIES(frame);
    struct render_state *state = mlt_properties_get_data(props, "render.state", NULL);
    int64_t start = mlt_properties_get_int64(props, "render.start");
    int count = mlt_properties_get_int(props, "render.count");

    float *pcm = mlt_pool_alloc(count * state->channels * (int) sizeof(float));
    if (!pcm)
        return 1;

    /* A nonzero stereo ramp carrying the absolute source sample number. */
    for (int i = 0; i < count; i++) {
        int64_t absolute = start + i;
        float left = (float) ((absolute % 97) + 1) / 100.0f;
        float right = (float) ((absolute % 89) + 1) / 100.0f + 0.05f;
        pcm[i * 2 + 0] = left;
        pcm[i * 2 + 1] = right;
    }

    *data = pcm;
    *format = mlt_audio_f32le;
    *frequency = state->rate;
    *channels = state->channels;
    *samples = count;
    mlt_frame_set_audio(frame,
                        pcm,
                        mlt_audio_f32le,
                        count * state->channels * (int) sizeof(float),
                        mlt_pool_release);
    return 0;
}

static int render_get_image(mlt_frame frame,
                            uint8_t **image,
                            mlt_image_format *format,
                            int *width,
                            int *height,
                            int writable)
{
    (void) writable;
    int position = mlt_frame_get_position(frame);
    *width = 16;
    *height = 8;
    *format = mlt_image_yuv422;
    *image = mlt_pool_alloc(256);
    if (!*image)
        return 1;
    for (int i = 0; i < 256; i += 2) {
        (*image)[i] = (uint8_t) (40 + position);
        (*image)[i + 1] = 128;
    }
    mlt_frame_set_image(frame, *image, 256, mlt_pool_release);
    return 0;
}

static int render_get_frame(mlt_producer producer, mlt_frame_ptr out, int track)
{
    (void) track;
    mlt_properties pp = MLT_PRODUCER_PROPERTIES(producer);
    struct render_state *state = mlt_properties_get_data(pp, "render.state", NULL);
    int position = mlt_producer_position(producer);
    mlt_profile profile = mlt_service_profile(MLT_PRODUCER_SERVICE(producer));

    int64_t start = mlt_audio_calculate_samples_to_position(
        mlt_profile_fps(profile), state->rate, position);
    int64_t end = mlt_audio_calculate_samples_to_position(
        mlt_profile_fps(profile), state->rate, position + 1);

    mlt_frame frame = mlt_frame_init(MLT_PRODUCER_SERVICE(producer));
    if (!frame)
        return 1;
    mlt_frame_set_position(frame, position);
    mlt_properties fp = MLT_FRAME_PROPERTIES(frame);
    mlt_properties_set_data(fp, "render.state", state, 0, NULL, NULL);
    mlt_properties_set_int64(fp, "render.start", start);
    mlt_properties_set_int(fp, "render.count", (int) (end - start));
    mlt_frame_push_get_image(frame, render_get_image);
    mlt_frame_push_audio(frame, render_get_audio);
    mlt_producer_prepare_next(producer);
    *out = frame;
    return 0;
}

static mlt_profile make_profile(int num, int den)
{
    mlt_profile profile = calloc(1, sizeof(struct mlt_profile_s));
    if (!profile)
        return NULL;
    profile->frame_rate_num = num;
    profile->frame_rate_den = den;
    profile->width = 16;
    profile->height = 8;
    profile->progressive = 1;
    profile->sample_aspect_num = profile->sample_aspect_den = 1;
    profile->display_aspect_num = 2;
    profile->display_aspect_den = 1;
    profile->colorspace = 601;
    return profile;
}

static void put_u16(FILE *f, uint16_t v)
{
    uint8_t b[2] = {v & 0xff, (v >> 8) & 0xff};
    fwrite(b, 1, 2, f);
}

static void put_u32(FILE *f, uint32_t v)
{
    uint8_t b[4] = {v & 0xff, (v >> 8) & 0xff, (v >> 16) & 0xff, (v >> 24) & 0xff};
    fwrite(b, 1, 4, f);
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: %s output.wav\n", argv[0]);
        return 2;
    }

    int status = 1;
    FILE *file = NULL;
    int16_t *pcm16 = NULL;
    mlt_profile source_profile = NULL;
    mlt_profile output_profile = NULL;
    mlt_producer source = NULL;
    mlt_producer conform = NULL;

    mlt_factory_init(".task-build/empty-modules");

    source_profile = make_profile(SOURCE_FPS_NUM, SOURCE_FPS_DEN);
    output_profile = make_profile(OUTPUT_FPS_NUM, OUTPUT_FPS_DEN);
    if (!source_profile || !output_profile)
        goto cleanup;

    struct render_state state = {SOURCE_RATE, CHANNELS, SOURCE_FRAMES};
    source = mlt_producer_new(source_profile);
    if (!source)
        goto cleanup;
    source->get_frame = render_get_frame;
    mlt_properties_set_data(MLT_PRODUCER_PROPERTIES(source),
                            "render.state",
                            &state,
                            0,
                            NULL,
                            NULL);
    mlt_properties_set_int(MLT_PRODUCER_PROPERTIES(source), "length", SOURCE_FRAMES);
    mlt_producer_set_in_and_out(source, 0, SOURCE_FRAMES - 1);
    mlt_producer_set_speed(source, 1.0);

    conform = mlt_producer_conform(output_profile,
                                   source,
                                   SOURCE_RATE,
                                   OUTPUT_RATE,
                                   CHANNELS);
    if (!conform)
        goto cleanup;

    int frames = mlt_producer_get_length(conform);
    int64_t total_samples
        = mlt_audio_calculate_samples_to_position((float) OUTPUT_FPS_NUM / OUTPUT_FPS_DEN,
                                                  OUTPUT_RATE,
                                                  frames);
    if (frames <= 0 || total_samples <= 0
        || total_samples > INT32_MAX / (CHANNELS * (int) sizeof(int16_t)))
        goto cleanup;

    size_t total_values = (size_t) total_samples * CHANNELS;
    pcm16 = malloc(total_values * sizeof(int16_t));
    if (!pcm16)
        goto cleanup;

    size_t written = 0;
    for (int n = 0; n < frames; n++) {
        mlt_producer_seek(conform, n);
        mlt_frame frame = NULL;
        if (mlt_service_get_frame(MLT_PRODUCER_SERVICE(conform), &frame, 0))
            goto cleanup;

        void *buffer = NULL;
        mlt_audio_format format = mlt_audio_f32le;
        int frequency = OUTPUT_RATE;
        int channels = CHANNELS;
        int samples = 0;
        int error = mlt_frame_get_audio(frame,
                                        &buffer,
                                        &format,
                                        &frequency,
                                        &channels,
                                        &samples);
        if (error || !buffer || format != mlt_audio_f32le || frequency != OUTPUT_RATE
            || channels != CHANNELS || samples <= 0) {
            mlt_frame_close(frame);
            goto cleanup;
        }

        float *floats = buffer;
        for (int i = 0; i < samples * CHANNELS; i++) {
            float scaled = floats[i] * 32767.0f;
            if (scaled > 32767.0f)
                scaled = 32767.0f;
            if (scaled < -32768.0f)
                scaled = -32768.0f;
            pcm16[written++] = (int16_t) lrintf(scaled);
        }
        mlt_frame_close(frame);
    }

    if (written != total_values)
        goto cleanup;

    file = fopen(argv[1], "wb");
    if (!file)
        goto cleanup;

    uint32_t data_bytes = (uint32_t) (total_values * sizeof(int16_t));
    uint32_t riff_size = 36u + data_bytes;
    fwrite("RIFF", 1, 4, file);
    put_u32(file, riff_size);
    fwrite("WAVE", 1, 4, file);
    fwrite("fmt ", 1, 4, file);
    put_u32(file, 16);
    put_u16(file, 1); /* PCM */
    put_u16(file, CHANNELS);
    put_u32(file, OUTPUT_RATE);
    put_u32(file, OUTPUT_RATE * CHANNELS * (uint32_t) sizeof(int16_t));
    put_u16(file, CHANNELS * (uint16_t) sizeof(int16_t));
    put_u16(file, 16);
    fwrite("data", 1, 4, file);
    put_u32(file, data_bytes);
    if (fwrite(pcm16, sizeof(int16_t), total_values, file) != total_values)
        goto cleanup;
    if (fclose(file) != 0) {
        file = NULL;
        remove(argv[1]);
        goto cleanup;
    }
    file = NULL;
    status = 0;
    printf("wrote %s: %d frames, %" PRId64 " stereo samples\n",
           argv[1],
           frames,
           total_samples);

cleanup:
    if (file) {
        fclose(file);
        remove(argv[1]);
    }
    free(pcm16);
    if (conform)
        mlt_producer_close(conform);
    if (source)
        mlt_producer_close(source);
    if (source_profile)
        mlt_profile_close(source_profile);
    if (output_profile)
        mlt_profile_close(output_profile);
    mlt_factory_close();
    if (status)
        fprintf(stderr, "conform_render failed; removed any partial output\n");
    return status;
}

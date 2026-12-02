/*
 * segmented_rates.c - task checks for mixed sample-rate segmented playback.
 *
 * Registered through task_support/check.h (no custom main). Three groups:
 *   timeline  - shared rational timeline, boundaries and unsupported rates
 *   phase     - interpolation, seams, chunk stability, nested/flatten identity
 *   seek_loop - output-coordinate seeks, segment loops and keep loops
 *
 * Every expected value below is computed by standalone reference helpers
 * (rational LCM/ceil math + independent linear interpolation); none of the
 * new segmented mapping functions are used to generate expectations.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/stat.h>
#include <sys/types.h>

#include "task_support/check.h"
#include "src/vgmstream.h"
#include "src/layout/layout.h"
#include "src/layout/segmented_mix.h"
#include "src/util/layout_utils.h"
#include "src/base/render.h"
#include "src/base/seek.h"
#include "src/base/sbuf.h"
#include "src/streamfile.h"

/* ------------------------------------------------------------------ */
/* small helpers                                                       */
/* ------------------------------------------------------------------ */

#define TEST_DIR ".task-build/seg_rates"
#define MAX_LEAVES 16
#define MAX_FRAMES 4000

static void put_u16(FILE* f, unsigned v) { fputc(v & 0xff, f); fputc((v >> 8) & 0xff, f); }
static void put_u32(FILE* f, unsigned v) { put_u16(f, v); put_u16(f, v >> 16); }

static int64_t ref_gcd(int64_t a, int64_t b) {
    while (b) { int64_t t = a % b; a = b; b = t; }
    return a;
}
static int64_t ref_lcm(int64_t a, int64_t b) { return a / ref_gcd(a, b) * b; }
static int64_t ref_ceil_div(int64_t a, int64_t b) { return (a + b - 1) / b; }

static int16_t clamp_s16(int64_t v) {
    if (v > 32767) return 32767;
    if (v < -32768) return -32768;
    return (int16_t)v;
}

typedef struct {
    char path[256];
    int rate;
    int channels;
    int samples;
    int16_t pcm[MAX_FRAMES * 2];
    int value_base;
} wav_file_t;

static int16_t pcm_value(int base, int frame, int ch) {
    int v = base + frame * 17 + ch * 29 - 12000;
    return clamp_s16(v);
}

static void write_wav(const wav_file_t* w) {
    FILE* f = fopen(w->path, "wb");
    if (!f) { perror("wav"); exit(2); }
    int data_bytes = w->samples * w->channels * 2;
    fwrite("RIFF", 1, 4, f);
    put_u32(f, 36 + data_bytes);
    fwrite("WAVEfmt ", 1, 8, f);
    put_u32(f, 16);
    put_u16(f, 1);                    /* PCM */
    put_u16(f, w->channels);
    put_u32(f, w->rate);
    put_u32(f, w->rate * w->channels * 2);
    put_u16(f, w->channels * 2);
    put_u16(f, 16);
    fwrite("data", 1, 4, f);
    put_u32(f, data_bytes);
    for (int i = 0; i < w->samples * w->channels; i++)
        put_u16(f, (uint16_t)w->pcm[i]);
    fclose(f);
}

static void make_wav(wav_file_t* w, const char* name, int rate, int channels, int samples, int base) {
    snprintf(w->path, sizeof(w->path), "%s/%s", TEST_DIR, name);
    w->rate = rate;
    w->channels = channels;
    w->samples = samples;
    w->value_base = base;
    for (int i = 0; i < samples; i++)
        for (int c = 0; c < channels; c++)
            w->pcm[i * channels + c] = pcm_value(base, i, c);
    write_wav(w);
}

static VGMSTREAM* load_wav(const char* path) {
    STREAMFILE* sf = open_stdio_streamfile(path);
    if (!sf) return NULL;
    VGMSTREAM* v = init_vgmstream_from_STREAMFILE(sf);
    close_streamfile(sf);
    return v;
}

static void write_txtp(const char* name, const char* body) {
    char path[300];
    snprintf(path, sizeof(path), "%s/%s", TEST_DIR, name);
    FILE* f = fopen(path, "wb");
    if (!f) { perror("txtp"); exit(2); }
    fputs(body, f);
    fclose(f);
}

static VGMSTREAM* load_txtp(const char* name) {
    char path[300];
    snprintf(path, sizeof(path), "%s/%s", TEST_DIR, name);
    STREAMFILE* sf = open_stdio_streamfile(path);
    if (!sf) return NULL;
    VGMSTREAM* v = init_vgmstream_from_STREAMFILE(sf);
    close_streamfile(sf);
    return v;
}

/* ------------------------------------------------------------------ */
/* standalone reference timeline (no new mapping functions used)       */
/* ------------------------------------------------------------------ */

typedef struct {
    int count;
    int out_channels;
    int output_rate;
    int64_t tick_den;
    int32_t n[MAX_LEAVES];
    int32_t r[MAX_LEAVES];
    int32_t ch[MAX_LEAVES];
    int64_t start_tick[MAX_LEAVES];
    int64_t end_tick[MAX_LEAVES];
    int32_t out_start[MAX_LEAVES];
    int32_t out_end[MAX_LEAVES];
    int32_t total;
} ref_timeline_t;

static void ref_build(ref_timeline_t* t, const int32_t* n, const int32_t* r, const int32_t* ch, int count) {
    memset(t, 0, sizeof(*t));
    t->count = count;
    int64_t L = 1;
    int R = 0, maxch = 0;
    for (int i = 0; i < count; i++) {
        L = ref_lcm(L, r[i]);
        if (r[i] > R) R = r[i];
        if (ch[i] > maxch) maxch = ch[i];
        t->n[i] = n[i]; t->r[i] = r[i]; t->ch[i] = ch[i];
    }
    t->tick_den = L;
    t->output_rate = R;
    t->out_channels = maxch;

    int64_t tick = 0;
    for (int i = 0; i < count; i++) {
        t->start_tick[i] = tick;
        tick += (int64_t)n[i] * (L / r[i]);
        t->end_tick[i] = tick;
        t->out_start[i] = (int32_t)ref_ceil_div((int64_t)((__int128)R * t->start_tick[i]), L);
        t->out_end[i]   = (int32_t)ref_ceil_div((int64_t)((__int128)R * tick), L);
    }
    t->total = (int32_t)ref_ceil_div((int64_t)((__int128)R * tick), L);
}

/* native fractional position u = ri*(k/R - Ti); returns floor(u) + frac */
static void ref_native(const ref_timeline_t* t, int leaf, int32_t k,
        int32_t* p, int64_t* frac_num, int64_t* frac_den) {
    int64_t L = t->tick_den, R = t->output_rate, ri = t->r[leaf];
    __int128 num = (__int128)ri * k * L - (__int128)ri * R * t->start_tick[leaf];
    __int128 den = (__int128)R * L;
    __int128 pi = num / den;
    *p = (int32_t)pi;
    *frac_num = (int64_t)(num - pi * den);
    *frac_den = (int64_t)den;
}

/* map a native sample of a leaf onto the parent output timeline (ceil) */
static int32_t ref_leaf_map(const ref_timeline_t* t, int leaf, int32_t local) {
    int64_t tick = t->start_tick[leaf] + (int64_t)local * (t->tick_den / t->r[leaf]);
    return (int32_t)ref_ceil_div((int64_t)((__int128)t->output_rate * tick), t->tick_den);
}

/* full expected PCM for the timeline; leaves reference wav_file_t data */
static void ref_render(const ref_timeline_t* t, wav_file_t* const leaves[MAX_LEAVES],
        int16_t* out, int32_t out_frames) {
    for (int32_t k = 0; k < out_frames; k++) {
        /* find leaf */
        int leaf = 0;
        while (leaf < t->count - 1 && k >= t->out_end[leaf])
            leaf++;

        int32_t p;
        int64_t fn, fd;
        ref_native(t, leaf, k, &p, &fn, &fd);
        int32_t q = p + 1;
        if (q >= t->n[leaf]) q = t->n[leaf] - 1;

        for (int c = 0; c < t->out_channels; c++) {
            int16_t v = 0;
            if (c < t->ch[leaf]) {
                int16_t a = leaves[leaf]->pcm[p * t->ch[leaf] + c];
                int16_t b = (q == p) ? a : leaves[leaf]->pcm[q * t->ch[leaf] + c];
                __int128 num = (__int128)a * fd + (__int128)(b - a) * fn;
                __int128 rounded = num >= 0 ? (num + fd / 2) / fd : (num - fd / 2) / fd;
                v = clamp_s16((int64_t)rounded);
            }
            out[k * t->out_channels + c] = v;
        }
    }
}

/* ------------------------------------------------------------------ */
/* rendering helpers                                                   */
/* ------------------------------------------------------------------ */

static int render_chunked(VGMSTREAM* v, int16_t* out, int32_t frames, int chunk) {
    int channels = v->channels;
    int32_t done = 0;
    while (done < frames) {
        int32_t todo = frames - done;
        if (todo > chunk) todo = chunk;
        sbuf_t sb;
        sbuf_init_s16(&sb, out + (size_t)done * channels, todo, channels);
        rc_t rc = render_main(&sb, v);
        if (rc < 0 || sb.filled != todo)
            return -1;
        done += todo;
    }
    return 0;
}

static int render_full(VGMSTREAM* v, int16_t** out, int32_t frames) {
    int channels = v->channels;
    *out = malloc((size_t)frames * channels * sizeof(int16_t));
    if (!*out) return -1;
    return render_chunked(v, *out, frames, 512);
}

static VGMSTREAM* build_segmented(wav_file_t** wavs, int count,
        int loop_flag, int loop_start_segment, int loop_end_segment) {
    segmented_layout_data* d = init_layout_segmented(count);
    if (!d) return NULL;
    for (int i = 0; i < count; i++) {
        d->segments[i] = load_wav(wavs[i]->path);
        if (!d->segments[i]) { free_layout_segmented(d); return NULL; }
    }
    if (!setup_layout_segmented(d)) {
        free_layout_segmented(d);
        return NULL;
    }
    VGMSTREAM* v = allocate_segmented_vgmstream(d, loop_flag, loop_start_segment, loop_end_segment);
    if (!v) return NULL;
    setup_vgmstream(v);
    return v;
}

static void ref_from_wavs(ref_timeline_t* t, wav_file_t* const wavs[MAX_LEAVES], int count) {
    int32_t n[MAX_LEAVES], r[MAX_LEAVES], ch[MAX_LEAVES];
    for (int i = 0; i < count; i++) {
        n[i] = wavs[i]->samples;
        r[i] = wavs[i]->rate;
        ch[i] = wavs[i]->channels;
    }
    ref_build(t, n, r, ch, count);
}

/* compare whole rendered stream against the reference timeline */
static int check_matches_ref(VGMSTREAM* v, const ref_timeline_t* t,
        wav_file_t* const leaves[MAX_LEAVES], int32_t frames) {
    int16_t* got = NULL;
    int16_t* exp = malloc((size_t)frames * t->out_channels * sizeof(int16_t));
    if (!exp) return 1;
    ref_render(t, leaves, exp, frames);

    if (render_full(v, &got, frames) < 0) { free(exp); return 1; }

    for (int32_t k = 0; k < frames * t->out_channels; k++) {
        int diff = got[k] - exp[k];
        if (diff < -1 || diff > 1) {
            fprintf(stderr, "pcm mismatch at frame/sample %d: got=%d exp=%d\n",
                    k / t->out_channels, got[k], exp[k]);
            free(exp); free(got);
            return 1;
        }
    }
    free(exp); free(got);
    return 0;
}

/* ------------------------------------------------------------------ */
/* fixture setup                                                       */
/* ------------------------------------------------------------------ */

static wav_file_t w_mono_a, w_mono_b, w_mono_c, w_mono_d, w_tiny1, w_tiny2,
                  w_stereo_a, w_stereo_b, w_odd_a, w_odd_b, w_keep,
                  w_all[9], w_same1, w_same2, w_rep;

static void setup_fixtures(void) {
    mkdir(TEST_DIR, 0755);

    /* fractional timeline: 16000 vs 48000 (ratio 1:3) and 44100/48000 */
    make_wav(&w_mono_a, "a16k.wav",   16000, 1, 100,  1000);
    make_wav(&w_mono_b, "b48k.wav",   48000, 1, 237,  4000);
    make_wav(&w_mono_c, "c44100.wav", 44100, 1, 173,  7000);
    make_wav(&w_mono_d, "d22050.wav", 22050, 1, 91,  10000);

    /* very short leaves */
    make_wav(&w_tiny1, "tiny8k.wav",   8000, 1, 1, 2000);
    make_wav(&w_tiny2, "tiny32k.wav", 32000, 1, 2, 5000);

    make_wav(&w_stereo_a, "s24k.wav",  24000, 2, 131, 3000);
    make_wav(&w_stereo_b, "s96k.wav",  96000, 2, 301, 8000);

    /* mixed channel counts (mono + stereo), mixing keeps existing path */
    make_wav(&w_odd_a, "odd11k.wav", 11025, 1, 64, 6000);
    make_wav(&w_odd_b, "odd48k.wav", 48000, 2, 128, 9000);

    /* internal loop points for loop_mode=keep tests */
    make_wav(&w_keep, "keep32k.wav", 32000, 1, 120, 2500);

    /* one wav per supported rate */
    static const int rates[9] = { 8000, 11025, 16000, 22050, 24000, 32000, 44100, 48000, 96000 };
    for (int i = 0; i < 9; i++) {
        char name[64];
        snprintf(name, sizeof(name), "all%d.wav", rates[i]);
        make_wav(&w_all[i], name, rates[i], 1, 37 + i * 11, 1000 + i * 900);
    }

    /* same-rate material (including an unlisted rate) */
    make_wav(&w_same1, "same12345a.wav", 12345, 1, 80, 1500);
    make_wav(&w_same2, "same12345b.wav", 12345, 1, 55, 4500);
    make_wav(&w_rep,   "rep16k.wav",     16000, 1, 47, 7500);
}

/* ================================================================== */
/* timeline group                                                      */
/* ================================================================== */

static int case_timeline_basic(void) {
    wav_file_t* leaves[3] = { &w_mono_a, &w_mono_b, &w_mono_c };
    ref_timeline_t ref;
    ref_from_wavs(&ref, leaves, 3);

    VGMSTREAM* v = build_segmented(leaves, 3, 0, 0, 0);
    TASK_CHECK(v != NULL);
    TASK_CHECK(v->sample_rate == 48000);
    TASK_CHECK(v->num_samples == ref.total);

    segmented_layout_data* d = v->layout_data;
    TASK_CHECK(d->rate_info != NULL);
    TASK_CHECK(d->rate_mixed && d->rate_supported);

    for (int i = 0; i < 3; i++) {
        TASK_CHECK(d->rate_info->out_start[i] == ref.out_start[i]);
        TASK_CHECK(d->rate_info->out_end[i] == ref.out_end[i]);
    }
    TASK_CHECK(d->rate_info->total_samples == ref.total);

    /* per-segment rounded lengths must not be used as the total */
    int32_t summed = 0;
    for (int i = 0; i < 3; i++)
        summed += ref.out_end[i] - ref.out_start[i];
    TASK_CHECK(summed >= ref.total); /* rounded pieces over-cover; total comes from the axis */

    TASK_CHECK(check_matches_ref(v, &ref, leaves, ref.total) == 0);
    close_vgmstream(v);
    return 0;
}

static int case_timeline_all_rates(void) {
    wav_file_t* leaves[9];
    for (int i = 0; i < 9; i++) leaves[i] = &w_all[i];
    ref_timeline_t ref;
    ref_from_wavs(&ref, leaves, 9);

    VGMSTREAM* v = build_segmented(leaves, 9, 0, 0, 0);
    TASK_CHECK(v != NULL);
    TASK_CHECK(v->sample_rate == 96000);
    TASK_CHECK(v->num_samples == ref.total);

    segmented_layout_data* sr = v->layout_data;
    for (int i = 0; i < 9; i++) {
        TASK_CHECK(sr->rate_info->out_start[i] == ref.out_start[i]);
        TASK_CHECK(sr->rate_info->out_end[i] == ref.out_end[i]);
    }
    TASK_CHECK(check_matches_ref(v, &ref, leaves, ref.total) == 0);
    close_vgmstream(v);
    return 0;
}

static int case_timeline_tiny_and_fraction(void) {
    wav_file_t* leaves[4] = { &w_tiny1, &w_mono_b, &w_tiny2, &w_mono_c };
    ref_timeline_t ref;
    ref_from_wavs(&ref, leaves, 4);

    VGMSTREAM* v = build_segmented(leaves, 4, 0, 0, 0);
    TASK_CHECK(v != NULL);
    TASK_CHECK(v->num_samples == ref.total);

    /* one-frame leaf still occupies >= 1 output frame and boundaries are ceil'd */
    TASK_CHECK(ref.out_end[0] - ref.out_start[0] >= 1);
    TASK_CHECK(ref.out_start[1] == ref.out_end[0]);
    for (int i = 0; i < 4; i++) {
        /* R*Ti fractional somewhere in this chain */
        int64_t R = ref.output_rate, L = ref.tick_den;
        if ((R * ref.start_tick[i]) % L != 0) {
            TASK_CHECK((R * ref.start_tick[i]) / L + 1 == ref.out_start[i]);
        }
    }
    TASK_CHECK(check_matches_ref(v, &ref, leaves, ref.total) == 0);
    close_vgmstream(v);
    return 0;
}

static int case_timeline_stereo(void) {
    wav_file_t* leaves[2] = { &w_stereo_a, &w_stereo_b };
    ref_timeline_t ref;
    ref_from_wavs(&ref, leaves, 2);

    VGMSTREAM* v = build_segmented(leaves, 2, 0, 0, 0);
    TASK_CHECK(v != NULL);
    TASK_CHECK(v->channels == 2);
    TASK_CHECK(v->sample_rate == 96000);
    TASK_CHECK(v->num_samples == ref.total);
    TASK_CHECK(check_matches_ref(v, &ref, leaves, ref.total) == 0);
    close_vgmstream(v);
    return 0;
}

static int case_timeline_mixed_channels(void) {
    wav_file_t* leaves[2] = { &w_odd_a, &w_odd_b };
    ref_timeline_t ref;
    ref_from_wavs(&ref, leaves, 2);

    VGMSTREAM* v = build_segmented(leaves, 2, 0, 0, 0);
    TASK_CHECK(v != NULL);
    TASK_CHECK(v->channels == 2);
    TASK_CHECK(v->num_samples == ref.total);
    TASK_CHECK(check_matches_ref(v, &ref, leaves, ref.total) == 0);
    close_vgmstream(v);
    return 0;
}

static int case_timeline_downmix_and_reset(void) {
    /* stereo segment downmixed to mono via the existing mixer, then joined
     * with a mono segment at a different rate: input channels (2) exceed the
     * output channels (1), exercising PCM-buffer/reset channel sizing */
    write_txtp("downmix.txtp",
        "s24k.wav #m1d\n"
        "a16k.wav\n"
        "mode = segments\n");

    VGMSTREAM* v = load_txtp("downmix.txtp");
    TASK_CHECK(v != NULL);
    TASK_CHECK(v->channels == 1);
    TASK_CHECK(v->sample_rate == 24000);
    segmented_layout_data* d = v->layout_data;
    TASK_CHECK(d->rate_info != NULL);
    TASK_CHECK(d->input_channels >= 2 && d->output_channels == 1);
    TASK_CHECK(d->rate_info->buffer_channels == 1);

    int32_t total = v->num_samples;
    int16_t* first = malloc((size_t)total * sizeof(int16_t));
    TASK_CHECK(render_chunked(v, first, total, 3) == 0);

    /* reset must not corrupt per-segment state; second render is identical */
    reset_vgmstream(v);
    int16_t* second = malloc((size_t)total * sizeof(int16_t));
    TASK_CHECK(render_chunked(v, second, total, 3) == 0);
    for (int32_t k = 0; k < total; k++)
        TASK_CHECK(first[k] == second[k]);

    free(first); free(second);
    close_vgmstream(v);
    return 0;
}

static int case_timeline_supported_set(void) {
    /* every listed rate is supported; nearby/unlisted rates are not */
    static const int listed[9] = { 8000, 11025, 16000, 22050, 24000, 32000, 44100, 48000, 96000 };
    for (int i = 0; i < 9; i++)
        TASK_CHECK(segmented_rate_supported(listed[i]));
    TASK_CHECK(segmented_rate_supported(12345) == false);
    TASK_CHECK(segmented_rate_supported(44099) == false);
    TASK_CHECK(segmented_rate_supported(48001) == false);
    TASK_CHECK(segmented_rate_supported(0) == false);

    int mixed_ok[2] = { 48000, 44100 };
    int same[2] = { 48000, 48000 };
    int mixed_bad[2] = { 12345, 48000 };
    TASK_CHECK(segmented_rate_allowed_set(mixed_ok, 2));
    TASK_CHECK(segmented_rate_allowed_set(same, 2) == false);
    TASK_CHECK(segmented_rate_allowed_set(mixed_bad, 2) == false);
    return 0;
}

static int case_timeline_same_rate_and_unsupported(void) {
    /* unlisted rate, but same-rate combination must stay usable and exact */
    wav_file_t* same[2] = { &w_same1, &w_same2 };
    VGMSTREAM* v = build_segmented(same, 2, 0, 0, 0);
    TASK_CHECK(v != NULL);
    segmented_layout_data* d = v->layout_data;
    TASK_CHECK(d->rate_info == NULL);
    TASK_CHECK(v->sample_rate == 12345);
    TASK_CHECK(v->num_samples == w_same1.samples + w_same2.samples);

    int16_t* got = NULL;
    TASK_CHECK(render_full(v, &got, v->num_samples) == 0);
    for (int k = 0; k < w_same1.samples; k++)
        TASK_CHECK(got[k] == w_same1.pcm[k]);
    for (int k = 0; k < w_same2.samples; k++)
        TASK_CHECK(got[w_same1.samples + k] == w_same2.pcm[k]);
    close_vgmstream(v);
    free(got);

    /* mixed combination containing an unlisted rate is explicitly rejected */
    segmented_layout_data* dd = init_layout_segmented(2);
    TASK_CHECK(dd != NULL);
    dd->segments[0] = load_wav(w_same1.path);
    dd->segments[1] = load_wav(w_mono_a.path);
    TASK_CHECK(dd->segments[0] && dd->segments[1]);
    TASK_CHECK(setup_layout_segmented(dd) == false);
    TASK_CHECK(dd->rate_supported == false);
    free_layout_segmented(dd);
    return 0;
}

static int case_timeline_txtp_load(void) {
    write_txtp("plain.txtp",
        "a16k.wav\n"
        "b48k.wav\n"
        "c44100.wav\n"
        "mode = segments\n");

    wav_file_t* leaves[3] = { &w_mono_a, &w_mono_b, &w_mono_c };
    ref_timeline_t ref;
    ref_from_wavs(&ref, leaves, 3);

    VGMSTREAM* v = load_txtp("plain.txtp");
    TASK_CHECK(v != NULL);
    TASK_CHECK(v->layout_type == layout_segmented);
    TASK_CHECK(v->sample_rate == 48000);
    TASK_CHECK(v->num_samples == ref.total);
    TASK_CHECK(check_matches_ref(v, &ref, leaves, ref.total) == 0);
    close_vgmstream(v);
    return 0;
}

/* ================================================================== */
/* phase group                                                         */
/* ================================================================== */

static int case_phase_chunk_equivalence(void) {
    wav_file_t* leaves[3] = { &w_mono_a, &w_mono_d, &w_mono_b };
    ref_timeline_t ref;
    ref_from_wavs(&ref, leaves, 3);

    static const int chunks[] = { 1, 2, 3, 5, 7, 13, 64, 127, 512, 1000 };
    int16_t* ref_pcm = malloc((size_t)ref.total * sizeof(int16_t));
    ref_render(&ref, leaves, ref_pcm, ref.total);

    /* canonical whole-block render; every other chunking must be bit-identical */
    VGMSTREAM* v0 = build_segmented(leaves, 3, 0, 0, 0);
    TASK_CHECK(v0 != NULL);
    int16_t* canonical = malloc((size_t)ref.total * sizeof(int16_t));
    TASK_CHECK(render_chunked(v0, canonical, ref.total, ref.total) == 0);
    close_vgmstream(v0);

    for (size_t ci = 0; ci < sizeof(chunks) / sizeof(chunks[0]); ci++) {
        VGMSTREAM* v = build_segmented(leaves, 3, 0, 0, 0);
        TASK_CHECK(v != NULL);
        int16_t* got = malloc((size_t)ref.total * sizeof(int16_t));
        TASK_CHECK(render_chunked(v, got, ref.total, chunks[ci]) == 0);
        for (int32_t k = 0; k < ref.total; k++) {
            /* exact: whole-block and arbitrary chunking must match */
            TASK_CHECK(got[k] == canonical[k]);
            int diff = got[k] - ref_pcm[k];
            TASK_CHECK(diff >= -1 && diff <= 1);
        }
        free(got);
        close_vgmstream(v);
    }
    free(canonical);
    free(ref_pcm);
    return 0;
}

static int case_phase_seams_clamped(void) {
    wav_file_t* leaves[3] = { &w_mono_a, &w_tiny2, &w_mono_b };
    ref_timeline_t ref;
    ref_from_wavs(&ref, leaves, 3);

    VGMSTREAM* v = build_segmented(leaves, 3, 0, 0, 0);
    TASK_CHECK(v != NULL);
    int16_t* got = NULL;
    TASK_CHECK(render_full(v, &got, ref.total) == 0);

    for (int i = 0; i < 3; i++) {
        /* last output frame of each leaf: right neighbour clamped to Ni-1,
         * so it must equal the leaf's final native frame (no cross-seam mix) */
        int32_t k = ref.out_end[i] - 1;
        int32_t p; int64_t fn, fd;
        ref_native(&ref, i, k, &p, &fn, &fd);
        TASK_CHECK(p == ref.n[i] - 1);
        TASK_CHECK(got[k] == leaves[i]->pcm[ref.n[i] - 1]);

        /* first output frame maps to native frame 0 */
        int32_t p0;
        ref_native(&ref, i, ref.out_start[i], &p0, &fn, &fd);
        TASK_CHECK(p0 == 0);
        int diff = got[ref.out_start[i]] - leaves[i]->pcm[0];
        TASK_CHECK(diff >= -1 && diff <= 1);
    }
    free(got);
    close_vgmstream(v);
    return 0;
}

static int case_phase_nested_vs_flat(void) {
    wav_file_t* flat_leaves[4] = { &w_mono_a, &w_mono_b, &w_mono_c, &w_mono_d };
    ref_timeline_t ref;
    ref_from_wavs(&ref, flat_leaves, 4);

    /* direct construction: outer segmented over an inner segmented */
    segmented_layout_data* inner = init_layout_segmented(2);
    TASK_CHECK(inner != NULL);
    inner->segments[0] = load_wav(w_mono_a.path);
    inner->segments[1] = load_wav(w_mono_b.path);
    TASK_CHECK(setup_layout_segmented(inner));
    VGMSTREAM* vinner = allocate_segmented_vgmstream(inner, 0, 0, 0);
    TASK_CHECK(vinner != NULL);
    setup_vgmstream(vinner);

    segmented_layout_data* outer = init_layout_segmented(3);
    TASK_CHECK(outer != NULL);
    outer->segments[0] = vinner;
    outer->segments[1] = load_wav(w_mono_c.path);
    outer->segments[2] = load_wav(w_mono_d.path);
    TASK_CHECK(setup_layout_segmented(outer));
    VGMSTREAM* vnested = allocate_segmented_vgmstream(outer, 0, 0, 0);
    TASK_CHECK(vnested != NULL);
    setup_vgmstream(vnested);

    TASK_CHECK(vnested->sample_rate == 48000);
    TASK_CHECK(vnested->num_samples == ref.total);

    /* outer timeline is built from flattened leaves, not rounded child length */
    TASK_CHECK(outer->rate_info->leaf_count == 4);
    for (int i = 0; i < 4; i++) {
        TASK_CHECK(outer->rate_info->out_start[i] == ref.out_start[i]);
        TASK_CHECK(outer->rate_info->out_end[i] == ref.out_end[i]);
    }

    /* sample-identical to the flattened direct segmented stream */
    VGMSTREAM* vflat = build_segmented(flat_leaves, 4, 0, 0, 0);
    TASK_CHECK(vflat != NULL);
    int16_t* got_nested = NULL;
    int16_t* got_flat = NULL;
    TASK_CHECK(render_full(vnested, &got_nested, ref.total) == 0);
    TASK_CHECK(render_full(vflat, &got_flat, ref.total) == 0);
    for (int32_t k = 0; k < ref.total; k++)
        TASK_CHECK(got_nested[k] == got_flat[k]); /* exact: no second interpolation */

    free(got_nested); free(got_flat);
    close_vgmstream(vnested);
    close_vgmstream(vflat);
    return 0;
}

static int case_phase_nested_txtp_groups(void) {
    write_txtp("nested.txtp",
        "  a16k.wav\n"
        "  b48k.wav\n"
        "group = -S2\n"
        "  c44100.wav\n"
        "  d22050.wav\n"
        "group = -S2\n");

    wav_file_t* flat_leaves[4] = { &w_mono_a, &w_mono_b, &w_mono_c, &w_mono_d };
    ref_timeline_t ref;
    ref_from_wavs(&ref, flat_leaves, 4);

    VGMSTREAM* v = load_txtp("nested.txtp");
    TASK_CHECK(v != NULL);
    TASK_CHECK(v->layout_type == layout_segmented);
    TASK_CHECK(v->num_samples == ref.total);

    VGMSTREAM* vflat = build_segmented(flat_leaves, 4, 0, 0, 0);
    TASK_CHECK(vflat != NULL);
    int16_t* got = NULL;
    int16_t* flat = NULL;
    TASK_CHECK(render_full(v, &got, ref.total) == 0);
    TASK_CHECK(render_full(vflat, &flat, ref.total) == 0);
    for (int32_t k = 0; k < ref.total; k++)
        TASK_CHECK(got[k] == flat[k]);

    free(got); free(flat);
    close_vgmstream(v);
    close_vgmstream(vflat);
    return 0;
}

static int case_phase_repeated_reference(void) {
    /* same substream referenced twice: per-occurrence state must not bleed */
    segmented_layout_data* d = init_layout_segmented(3);
    TASK_CHECK(d != NULL);
    d->segments[0] = load_wav(w_rep.path);
    d->segments[1] = load_wav(w_mono_b.path);
    d->segments[2] = d->segments[0]; /* repeated reference */
    TASK_CHECK(setup_layout_segmented(d));
    VGMSTREAM* v = allocate_segmented_vgmstream(d, 0, 0, 0);
    TASK_CHECK(v != NULL);
    setup_vgmstream(v);

    wav_file_t* leaves[3] = { &w_rep, &w_mono_b, &w_rep };
    ref_timeline_t ref;
    ref_from_wavs(&ref, leaves, 3);
    TASK_CHECK(v->num_samples == ref.total);
    TASK_CHECK(check_matches_ref(v, &ref, leaves, ref.total) == 0);
    close_vgmstream(v);
    return 0;
}

static int case_phase_same_rate_chunks(void) {
    /* same-rate parallel stream: plain copies through every chunk size */
    wav_file_t* leaves[2] = { &w_mono_a, &w_mono_a };
    VGMSTREAM* v = build_segmented(leaves, 2, 0, 0, 0);
    TASK_CHECK(v != NULL);
    TASK_CHECK(((segmented_layout_data*)v->layout_data)->rate_info == NULL);
    int32_t total = 2 * w_mono_a.samples;

    static const int chunks[] = { 1, 3, 17, 64 };
    for (size_t ci = 0; ci < sizeof(chunks) / sizeof(chunks[0]); ci++) {
        reset_vgmstream(v);
        int16_t* got = malloc((size_t)total * sizeof(int16_t));
        TASK_CHECK(render_chunked(v, got, total, chunks[ci]) == 0);
        for (int32_t k = 0; k < total; k++)
            TASK_CHECK(got[k] == w_mono_a.pcm[k % w_mono_a.samples]);
        free(got);
    }
    close_vgmstream(v);
    return 0;
}

/* ================================================================== */
/* seek_loop group                                                     */
/* ================================================================== */

static int case_seek_basic_forward_back(void) {
    wav_file_t* leaves[3] = { &w_mono_a, &w_mono_b, &w_mono_c };
    ref_timeline_t ref;
    ref_from_wavs(&ref, leaves, 3);

    int16_t* expected = malloc((size_t)ref.total * sizeof(int16_t));
    ref_render(&ref, leaves, expected, ref.total);

    /* ground truth produced by decoding once from the start, in odd chunks */
    VGMSTREAM* seqv = build_segmented(leaves, 3, 0, 0, 0);
    TASK_CHECK(seqv != NULL);
    int16_t* sequential = NULL;
    TASK_CHECK(render_full(seqv, &sequential, ref.total) == 0);

    VGMSTREAM* v = build_segmented(leaves, 3, 0, 0, 0);
    TASK_CHECK(v != NULL);

    static const int32_t points[] = { 0, 1, 7, 33, 100, 150, 250, 300 };
    for (size_t pi = 0; pi < sizeof(points) / sizeof(points[0]); pi++) {
        int32_t pos = points[pi];
        if (pos >= ref.total) continue;
        seek_vgmstream(v, pos);
        TASK_CHECK(v->current_sample == pos);

        int16_t chunk[64];
        int32_t todo = ref.total - pos;
        if (todo > 64) todo = 64;
        sbuf_t sb;
        sbuf_init_s16(&sb, chunk, todo, 1);
        TASK_CHECK(render_main(&sb, v) >= 0);
        TASK_CHECK(sb.filled == todo);
        for (int32_t k = 0; k < todo; k++) {
            int diff = chunk[k] - expected[pos + k];
            TASK_CHECK(diff >= -1 && diff <= 1);
            /* seeked frame must equal the same frame reached sequentially */
            TASK_CHECK(chunk[k] == sequential[pos + k]);
        }
    }

    /* back-and-forth seeks land on the same output every time */
    for (int repeat = 0; repeat < 3; repeat++) {
        seek_vgmstream(v, ref.out_start[2] + 2);
        int16_t one[3];
        sbuf_t sb;
        sbuf_init_s16(&sb, one, 3, 1);
        TASK_CHECK(render_main(&sb, v) >= 0);
        for (int k = 0; k < 3; k++) {
            int diff = one[k] - expected[ref.out_start[2] + 2 + k];
            TASK_CHECK(diff >= -1 && diff <= 1);
            TASK_CHECK(one[k] == sequential[ref.out_start[2] + 2 + k]);
        }
        seek_vgmstream(v, ref.out_start[1]);
        sbuf_init_s16(&sb, one, 3, 1);
        TASK_CHECK(render_main(&sb, v) >= 0);
        for (int k = 0; k < 3; k++) {
            int diff = one[k] - expected[ref.out_start[1] + k];
            TASK_CHECK(diff >= -1 && diff <= 1);
            TASK_CHECK(one[k] == sequential[ref.out_start[1] + k]);
        }
    }
    free(expected);
    free(sequential);
    close_vgmstream(seqv);
    close_vgmstream(v);
    return 0;
}

static int case_seek_cross_seam_chunks(void) {
    wav_file_t* leaves[4] = { &w_tiny1, &w_mono_a, &w_tiny2, &w_mono_d };
    ref_timeline_t ref;
    ref_from_wavs(&ref, leaves, 4);

    int16_t* expected = malloc((size_t)ref.total * sizeof(int16_t));
    ref_render(&ref, leaves, expected, ref.total);

    /* seek to just before every seam then read across it in tiny chunks */
    for (int i = 1; i < 4; i++) {
        int32_t seam = ref.out_start[i];
        int32_t pos = seam - 2;
        if (pos < 0) pos = 0;
        VGMSTREAM* v = build_segmented(leaves, 4, 0, 0, 0);
        TASK_CHECK(v != NULL);
        seek_vgmstream(v, pos);
        int16_t* got = malloc((size_t)(ref.total - pos) * sizeof(int16_t));
        TASK_CHECK(render_chunked(v, got, ref.total - pos, 1) == 0);
        for (int32_t k = 0; k < ref.total - pos; k++) {
            int diff = got[k] - expected[pos + k];
            TASK_CHECK(diff >= -1 && diff <= 1);
        }
        free(got);
        close_vgmstream(v);
    }
    free(expected);
    return 0;
}

static int case_segment_loop(void) {
    wav_file_t* leaves[3] = { &w_mono_a, &w_mono_b, &w_mono_d };
    ref_timeline_t ref;
    ref_from_wavs(&ref, leaves, 3);

    /* loop over segment 2 (0-based index 1) */
    VGMSTREAM* v = build_segmented(leaves, 3, 1, 1, 1);
    TASK_CHECK(v != NULL);
    TASK_CHECK(v->loop_flag);
    TASK_CHECK(v->loop_start_sample == ref.out_start[1]);
    TASK_CHECK(v->loop_end_sample == ref.out_end[1]);

    int16_t* base = malloc((size_t)ref.total * sizeof(int16_t));
    ref_render(&ref, leaves, base, ref.total);

    int32_t loop_len = v->loop_end_sample - v->loop_start_sample;
    int32_t play = ref.total + loop_len + 17;
    int16_t* got = malloc((size_t)play * sizeof(int16_t));
    TASK_CHECK(render_chunked(v, got, play, 11) == 0);

    /* the loop region repeats from loop_end, so absolute output maps back
     * as soon as loop_end is reached (the outro segment is never replayed) */
    for (int32_t k = 0; k < play; k++) {
        int32_t src;
        if (k < v->loop_end_sample)
            src = k;
        else
            src = v->loop_start_sample + (k - v->loop_end_sample) % loop_len;
        int diff = got[k] - base[src];
        TASK_CHECK(diff >= -1 && diff <= 1);
    }

    /* loop returns to the same output phase: loop point frame is stable */
    for (int32_t k = v->loop_end_sample; k < v->loop_end_sample + 3; k++) {
        int32_t src = v->loop_start_sample + (k - v->loop_end_sample) % loop_len;
        TASK_CHECK(got[k] == got[src] || abs(got[k] - got[src]) <= 1);
    }
    free(base); free(got);
    close_vgmstream(v);
    return 0;
}

static int case_keep_loop(void) {
    /* loop_mode=keep inherits the 2nd file's internal loop points,
     * mapped from its native coordinates to the parent timeline */
    write_txtp("keep.txtp",
        "a16k.wav\n"
        "keep32k.wav #I 10 90\n"
        "loop_start_segment = 2\n"
        "loop_end_segment = 2\n"
        "loop_mode = keep\n");

    wav_file_t* leaves[2] = { &w_mono_a, &w_keep };
    ref_timeline_t ref;
    ref_from_wavs(&ref, leaves, 2);

    VGMSTREAM* v = load_txtp("keep.txtp");
    TASK_CHECK(v != NULL);
    TASK_CHECK(v->loop_flag);
    TASK_CHECK(v->loop_start_sample == ref_leaf_map(&ref, 1, 10));
    TASK_CHECK(v->loop_end_sample == ref_leaf_map(&ref, 1, 90));

    int16_t* base = malloc((size_t)ref.total * sizeof(int16_t));
    ref_render(&ref, leaves, base, ref.total);

    int32_t loop_len = v->loop_end_sample - v->loop_start_sample;
    int32_t play = ref.total + loop_len + 23;
    int16_t* got = malloc((size_t)play * sizeof(int16_t));
    TASK_CHECK(render_chunked(v, got, play, 7) == 0);
    for (int32_t k = 0; k < play; k++) {
        int32_t src = k < v->loop_end_sample ? k
                : v->loop_start_sample + (k - v->loop_end_sample) % loop_len;
        int diff = got[k] - base[src];
        TASK_CHECK(diff >= -1 && diff <= 1);
    }
    free(base); free(got);
    close_vgmstream(v);
    return 0;
}

static int case_keep_loop_multi_segment(void) {
    /* keep loop spanning two segments: start from 2nd file's native point,
     * end at 3rd file's native point, both mapped to the parent timeline */
    write_txtp("keep2.txtp",
        "a16k.wav\n"
        "keep32k.wav #I 10 90\n"
        "c44100.wav #I 0\n"
        "loop_start_segment = 2\n"
        "loop_end_segment = 3\n"
        "loop_mode = keep\n");

    wav_file_t* leaves[3] = { &w_mono_a, &w_keep, &w_mono_c };
    ref_timeline_t ref;
    ref_from_wavs(&ref, leaves, 3);

    VGMSTREAM* v = load_txtp("keep2.txtp");
    TASK_CHECK(v != NULL);
    TASK_CHECK(v->loop_flag);
    TASK_CHECK(v->loop_start_sample == ref_leaf_map(&ref, 1, 10));
    TASK_CHECK(v->loop_end_sample == ref_leaf_map(&ref, 2, w_mono_c.samples));

    int16_t* base = malloc((size_t)ref.total * sizeof(int16_t));
    ref_render(&ref, leaves, base, ref.total);

    int32_t loop_len = v->loop_end_sample - v->loop_start_sample;
    int32_t play = v->loop_end_sample + loop_len + 13;
    int16_t* got = malloc((size_t)play * sizeof(int16_t));
    TASK_CHECK(render_chunked(v, got, play, 5) == 0);
    for (int32_t k = 0; k < play; k++) {
        int32_t src = k < v->loop_end_sample ? k
                : v->loop_start_sample + (k - v->loop_end_sample) % loop_len;
        int diff = got[k] - base[src];
        TASK_CHECK(diff >= -1 && diff <= 1);
    }
    free(base); free(got);
    close_vgmstream(v);
    return 0;
}

static int case_seek_then_loop_and_reset(void) {
    wav_file_t* leaves[3] = { &w_mono_a, &w_mono_b, &w_mono_c };
    ref_timeline_t ref;
    ref_from_wavs(&ref, leaves, 3);

    VGMSTREAM* v = build_segmented(leaves, 3, 1, 1, 2);
    TASK_CHECK(v != NULL);
    TASK_CHECK(v->loop_start_sample == ref.out_start[1]);
    TASK_CHECK(v->loop_end_sample == ref.out_end[2]);

    int16_t* base = malloc((size_t)ref.total * sizeof(int16_t));
    ref_render(&ref, leaves, base, ref.total);

    /* seek inside the loop region, then keep playing through a loop jump */
    int32_t pos = v->loop_start_sample + 5;
    seek_vgmstream(v, pos);
    int32_t loop_len = v->loop_end_sample - v->loop_start_sample;
    int32_t play = loop_len + 31;
    int16_t* got = malloc((size_t)play * sizeof(int16_t));
    TASK_CHECK(render_chunked(v, got, play, 9) == 0);
    for (int32_t k = 0; k < play; k++) {
        int32_t abs_pos = pos + k;
        int32_t src;
        if (abs_pos < v->loop_end_sample)
            src = abs_pos;
        else
            src = v->loop_start_sample + (abs_pos - v->loop_end_sample) % loop_len;
        int diff = got[k] - base[src];
        TASK_CHECK(diff >= -1 && diff <= 1);
    }
    free(got);

    /* reset restores the start exactly */
    reset_vgmstream(v);
    int16_t* fresh = malloc((size_t)ref.total * sizeof(int16_t));
    TASK_CHECK(render_chunked(v, fresh, ref.total, 13) == 0);
    for (int32_t k = 0; k < ref.total; k++) {
        int diff = fresh[k] - base[k];
        TASK_CHECK(diff >= -1 && diff <= 1);
    }
    free(fresh);
    free(base);
    close_vgmstream(v);
    return 0;
}

static int case_same_rate_keep_offset(void) {
    /* same-rate keep: the 2nd segment's internal loop points keep their
     * native meaning but must gain the cumulative frame offset */
    write_txtp("keepsame.txtp",
        "same12345a.wav\n"
        "same12345b.wav #I 5 40\n"
        "loop_start_segment = 2\n"
        "loop_end_segment = 2\n"
        "loop_mode = keep\n");

    VGMSTREAM* v = load_txtp("keepsame.txtp");
    TASK_CHECK(v != NULL);
    TASK_CHECK(v->layout_type == layout_segmented);
    TASK_CHECK(((segmented_layout_data*)v->layout_data)->rate_info == NULL);
    TASK_CHECK(v->loop_flag);
    TASK_CHECK(v->loop_start_sample == w_same1.samples + 5);
    TASK_CHECK(v->loop_end_sample == w_same1.samples + 40);
    close_vgmstream(v);
    return 0;
}

static int case_same_rate_seek_loop(void) {
    /* same-rate parallel: seek and segment loop keep original semantics */
    wav_file_t* leaves[2] = { &w_same1, &w_same2 };
    VGMSTREAM* v = build_segmented(leaves, 2, 1, 1, 1);
    TASK_CHECK(v != NULL);
    TASK_CHECK(((segmented_layout_data*)v->layout_data)->rate_info == NULL);
    TASK_CHECK(v->loop_start_sample == w_same1.samples);
    TASK_CHECK(v->loop_end_sample == w_same1.samples + w_same2.samples);

    seek_vgmstream(v, w_same1.samples + 7);
    int16_t got[16];
    sbuf_t sb;
    sbuf_init_s16(&sb, got, 16, 1);
    TASK_CHECK(render_main(&sb, v) >= 0);
    for (int k = 0; k < 16; k++)
        TASK_CHECK(got[k] == w_same2.pcm[7 + k]);

    close_vgmstream(v);
    return 0;
}

/* ------------------------------------------------------------------ */
/* registration                                                        */
/* ------------------------------------------------------------------ */

const struct task_case task_cases[] = {
    /* timeline */
    { "timeline", "basic_mixed",              case_timeline_basic },
    { "timeline", "all_supported_rates",      case_timeline_all_rates },
    { "timeline", "tiny_and_fractional",      case_timeline_tiny_and_fraction },
    { "timeline", "stereo",                   case_timeline_stereo },
    { "timeline", "mixed_channels",           case_timeline_mixed_channels },
    { "timeline", "downmix_buffer_sizing",    case_timeline_downmix_and_reset },
    { "timeline", "supported_rate_set",       case_timeline_supported_set },
    { "timeline", "same_rate_and_unsupported",case_timeline_same_rate_and_unsupported },
    { "timeline", "txtp_segments_load",       case_timeline_txtp_load },

    /* phase */
    { "phase", "chunk_equivalence",           case_phase_chunk_equivalence },
    { "phase", "seam_neighbour_clamped",      case_phase_seams_clamped },
    { "phase", "nested_vs_flattened",         case_phase_nested_vs_flat },
    { "phase", "nested_txtp_groups",          case_phase_nested_txtp_groups },
    { "phase", "repeated_substream",          case_phase_repeated_reference },
    { "phase", "same_rate_chunks",            case_phase_same_rate_chunks },

    /* seek_loop */
    { "seek_loop", "seek_forward_back",       case_seek_basic_forward_back },
    { "seek_loop", "seek_across_seams",       case_seek_cross_seam_chunks },
    { "seek_loop", "segment_loop",            case_segment_loop },
    { "seek_loop", "keep_internal_loop",      case_keep_loop },
    { "seek_loop", "keep_loop_two_segments",  case_keep_loop_multi_segment },
    { "seek_loop", "seek_then_loop_reset",    case_seek_then_loop_and_reset },
    { "seek_loop", "same_rate_keep_offset",   case_same_rate_keep_offset },
    { "seek_loop", "same_rate_seek_loop",     case_same_rate_seek_loop },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

/* fixtures are created lazily on first use through this constructor-like hook */
static void __attribute__((constructor)) seg_rates_setup(void) {
    setup_fixtures();
}

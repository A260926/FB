#include "segmented_mix.h"

#include "../vgmstream.h"
#include "../base/render.h"
#include "../base/seek.h"
#include "../base/decode.h"
#include "../base/mixing.h"
#include "../base/play_state.h"
#include "../base/sbuf.h"
#include "../util/log.h"

#include <stdlib.h>
#include <string.h>

#if defined(__SIZEOF_INT128__)
  typedef __int128 seg_int128_t;
  #define SEG_HAVE_INT128 1
#else
  #include <math.h>
#endif

const int segmented_supported_rates[SEGMENTED_RATE_COUNT] = {
    8000, 11025, 16000, 22050, 24000, 32000, 44100, 48000, 96000
};

bool segmented_rate_supported(int rate) {
    for (int i = 0; i < SEGMENTED_RATE_COUNT; i++) {
        if (segmented_supported_rates[i] == rate)
            return true;
    }
    return false;
}

bool segmented_rate_allowed_set(const int* rates, int count) {
    int distinct = 0;
    for (int i = 0; i < count; i++) {
        if (!segmented_rate_supported(rates[i]))
            return false;
        bool seen = false;
        for (int j = 0; j < i; j++) {
            if (rates[j] == rates[i]) { seen = true; break; }
        }
        if (!seen) distinct++;
    }
    return distinct > 1;
}

static int64_t seg_gcd(int64_t a, int64_t b) {
    while (b) { int64_t t = a % b; a = b; b = t; }
    return a;
}

static int64_t seg_lcm(int64_t a, int64_t b) {
    return a / seg_gcd(a, b) * b;
}

/* ceil(a * b / den) without overflow on the intermediate product */
static int64_t seg_ceil_product(int64_t a, int64_t b, int64_t den) {
#ifdef SEG_HAVE_INT128
    return (int64_t)(((seg_int128_t)a * b + den - 1) / den);
#else
    return (int64_t)ceill(((long double)a * (long double)b) / (long double)den);
#endif
}

/* ------------------------------------------------------------------------- */
/* timeline construction                                                     */
/* ------------------------------------------------------------------------- */

typedef struct {
    VGMSTREAM* vs;
    int child;              /* direct child index this leaf belongs to */
    int32_t samples;
    int32_t rate;
} leaf_desc_t;

static bool collect_leaves(VGMSTREAM* vs, int child, leaf_desc_t* leaves, int* count, int max, int64_t* lcm) {
    if (vs->layout_type == layout_segmented) {
        segmented_layout_data* inner = vs->layout_data;
        if (!inner || inner->segment_count <= 0) return false;
        for (int i = 0; i < inner->segment_count; i++) {
            if (!collect_leaves(inner->segments[i], child, leaves, count, max, lcm))
                return false;
        }
        return true;
    }

    if (*count >= max) return false;

    int32_t n = vgmstream_get_samples(vs);
    if (n <= 0) {
        VGM_LOG("SEGMENTED RATE: leaf with no samples\n");
        return false;
    }

    leaves[*count].vs = vs;
    leaves[*count].child = child;
    leaves[*count].samples = n;
    leaves[*count].rate = vs->sample_rate;
    (*count)++;
    *lcm = seg_lcm(*lcm, vs->sample_rate);
    return true;
}

segmented_rate_t* segmented_rate_init(segmented_layout_data* data, bool* supported) {
    if (supported) *supported = true;

    int group_count = data->segment_count;

    /* pass 1: validate direct children's output rates */
    int distinct = 0;
    for (int i = 0; i < group_count; i++) {
        int rate = data->segments[i]->sample_rate;
        if (!segmented_rate_supported(rate)) {
            if (supported) *supported = false;
            return NULL;
        }
        bool seen = false;
        for (int j = 0; j < i; j++) {
            if (data->segments[j]->sample_rate == rate) { seen = true; break; }
        }
        if (!seen) distinct++;
    }

    /* same rate: keep the original sample-copy path untouched */
    if (distinct <= 1)
        return NULL;

    /* pass 2: flatten nested segmented children into leaves */
    leaf_desc_t* desc = calloc(SEGMENTED_RATE_MAX_SEGMENTS, sizeof(leaf_desc_t));
    if (!desc) goto fail;

    int leaf_count = 0;
    int64_t tick_den = 1;
    for (int i = 0; i < group_count; i++) {
        if (!collect_leaves(data->segments[i], i, desc, &leaf_count, SEGMENTED_RATE_MAX_SEGMENTS, &tick_den))
            goto fail;
    }
    if (leaf_count <= 0) goto fail;

    /* nested children may hide unsupported leaf rates; validate every leaf */
    for (int i = 0; i < leaf_count; i++) {
        if (!segmented_rate_supported(desc[i].rate)) {
            if (supported) *supported = false;
            goto fail;
        }
    }

    int output_rate = 0;
    int max_leaf_channels = 0;
    for (int i = 0; i < leaf_count; i++) {
        if (desc[i].rate > output_rate) output_rate = desc[i].rate;
        int in_ch, out_ch;
        mixing_info(desc[i].vs, &in_ch, &out_ch);
        if (out_ch > max_leaf_channels) max_leaf_channels = out_ch;
    }

    segmented_rate_t* sr = calloc(1, sizeof(segmented_rate_t));
    if (!sr) goto fail;

    sr->leaf_count = leaf_count;
    sr->group_count = group_count;
    sr->tick_den = tick_den;
    sr->output_rate = output_rate;

    sr->leaves           = calloc(leaf_count, sizeof(VGMSTREAM*));
    sr->native_samples   = calloc(leaf_count, sizeof(int32_t));
    sr->rate             = calloc(leaf_count, sizeof(int32_t));
    sr->leaf_channels    = calloc(leaf_count, sizeof(int32_t));
    sr->start_tick       = calloc(leaf_count, sizeof(int64_t));
    sr->end_tick         = calloc(leaf_count, sizeof(int64_t));
    sr->out_start        = calloc(leaf_count, sizeof(int32_t));
    sr->out_end          = calloc(leaf_count, sizeof(int32_t));
    sr->native_pos       = calloc(leaf_count, sizeof(int32_t));
    sr->have_last        = calloc(leaf_count, sizeof(int));
    sr->group_out_start  = calloc(group_count, sizeof(int32_t));
    sr->group_out_end    = calloc(group_count, sizeof(int32_t));
    sr->group_start_tick = calloc(group_count, sizeof(int64_t));
    sr->group_rate       = calloc(group_count, sizeof(int32_t));
    if (!sr->leaves || !sr->native_samples || !sr->rate || !sr->leaf_channels ||
            !sr->start_tick || !sr->end_tick || !sr->out_start || !sr->out_end ||
            !sr->native_pos || !sr->have_last || !sr->group_out_start || !sr->group_out_end ||
            !sr->group_start_tick || !sr->group_rate)
        goto fail_sr;

    /* pass 3: exact rational timeline; ticks accumulate as integers only */
    int64_t tick = 0;
    int current_child = -1;
    for (int i = 0; i < leaf_count; i++) {
        int in_ch, out_ch;
        mixing_info(desc[i].vs, &in_ch, &out_ch);

        sr->leaves[i] = desc[i].vs;
        sr->native_samples[i] = desc[i].samples;
        sr->rate[i] = desc[i].rate;
        sr->leaf_channels[i] = out_ch;
        sr->start_tick[i] = tick;

        int64_t span = (int64_t)desc[i].samples * (tick_den / desc[i].rate);
        tick += span;
        sr->end_tick[i] = tick;

        /* output frames [ceil(R*Ti), ceil(R*(Ti + Ni/ri))) */
        sr->out_start[i] = (int32_t)seg_ceil_product(output_rate, sr->start_tick[i], tick_den);
        sr->out_end[i]   = (int32_t)seg_ceil_product(output_rate, tick, tick_den);

        if (desc[i].child != current_child) {
            int c = desc[i].child;
            sr->group_start_tick[c] = sr->start_tick[i];
            sr->group_out_start[c] = sr->out_start[i];
            sr->group_rate[c] = data->segments[c]->sample_rate;
            current_child = c;
        }
        sr->group_out_end[desc[i].child] = sr->out_end[i];
    }

    /* total length from the whole timeline, not from per-segment lengths */
    sr->total_samples = (int32_t)seg_ceil_product(output_rate, tick, tick_den);

    /* runtime buffers: fixed block size, grow only with channels/sample size */
    int sample_size = sfmt_get_sample_size(data->fmt);
    if (sample_size <= 0 || max_leaf_channels <= 0)
        goto fail_sr;

    sr->buffer_channels = max_leaf_channels;
    size_t block_bytes = (size_t)SEGMENTED_RATE_BLOCK_SAMPLES * max_leaf_channels * sample_size;
    sr->block_buf    = malloc(block_bytes);
    sr->out_buf      = malloc(block_bytes);
    sr->last_cache   = malloc((size_t)leaf_count * max_leaf_channels * sample_size);
    if (!sr->block_buf || !sr->out_buf || !sr->last_cache)
        goto fail_sr;

    sr->buf_owner = -1;
    sr->buf_start = 0;
    sr->buf_count = 0;
    sr->current_leaf = 0;
    sr->current_out = 0;

    free(desc);
    return sr;

fail_sr:
    segmented_rate_free(sr);
fail:
    free(desc);
    if (supported) *supported = false;
    return NULL;
}

void segmented_rate_free(segmented_rate_t* sr) {
    if (!sr) return;
    free(sr->leaves);
    free(sr->native_samples);
    free(sr->rate);
    free(sr->leaf_channels);
    free(sr->start_tick);
    free(sr->end_tick);
    free(sr->out_start);
    free(sr->out_end);
    free(sr->native_pos);
    free(sr->have_last);
    free(sr->group_out_start);
    free(sr->group_out_end);
    free(sr->group_start_tick);
    free(sr->group_rate);
    free(sr->block_buf);
    free(sr->out_buf);
    free(sr->last_cache);
    free(sr);
}

/* ------------------------------------------------------------------------- */
/* mapping helpers                                                           */
/* ------------------------------------------------------------------------- */

int segmented_rate_find_leaf(segmented_rate_t* sr, int32_t k) {
    /* sequential hint first */
    int i = sr->current_leaf;
    if (i >= sr->leaf_count) i = sr->leaf_count - 1;
    if (k >= sr->out_start[i]) {
        while (i < sr->leaf_count && k >= sr->out_end[i])
            i++;
        if (i >= sr->leaf_count) i = sr->leaf_count - 1;
        sr->current_leaf = i;
        return i;
    }
    /* binary search for seeks */
    int lo = 0, hi = sr->leaf_count - 1;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (k < sr->out_start[mid]) hi = mid;
        else if (k >= sr->out_end[mid]) lo = mid + 1;
        else { lo = mid; break; }
    }
    sr->current_leaf = lo;
    return lo;
}

void segmented_rate_native_pos(segmented_rate_t* sr, int leaf, int32_t k,
        int32_t* out_pos, int64_t* out_frac_num, int64_t* out_frac_den) {
    int64_t L = sr->tick_den;
    int64_t R = sr->output_rate;
    int64_t ri = sr->rate[leaf];

    /* u = ri * (k/R - Ti), all kept exact (128-bit) or via long double */
#ifdef SEG_HAVE_INT128
    seg_int128_t num = (seg_int128_t)ri * k * L - (seg_int128_t)ri * R * sr->start_tick[leaf];
    seg_int128_t den = (seg_int128_t)R * L;
    seg_int128_t p = num / den;
    seg_int128_t frac = num - p * den;
    *out_pos = (int32_t)p;
    *out_frac_num = (int64_t)frac;
    *out_frac_den = (int64_t)den;
#else
    long double u = (long double)ri * ((long double)k / (long double)R
            - (long double)sr->start_tick[leaf] / (long double)L);
    long double pf = floorl(u);
    *out_pos = (int32_t)pf;
    *out_frac_num = (int64_t)((u - pf) * 1.0e9);
    *out_frac_den = 1000000000;
#endif
}

int32_t segmented_rate_leaf_to_output(segmented_rate_t* sr, int leaf, int32_t local_sample) {
    int64_t tick = sr->start_tick[leaf] + (int64_t)local_sample * (sr->tick_den / sr->rate[leaf]);
    return (int32_t)seg_ceil_product(sr->output_rate, tick, sr->tick_den);
}

int32_t segmented_rate_map_child_sample(segmented_rate_t* sr, int child, int32_t child_sample) {
    int64_t tick = sr->group_start_tick[child] + (int64_t)child_sample * (sr->tick_den / sr->group_rate[child]);
    return (int32_t)seg_ceil_product(sr->output_rate, tick, sr->tick_den);
}

/* ------------------------------------------------------------------------- */
/* sample format access                                                      */
/* ------------------------------------------------------------------------- */

static double read_sample(const void* buf, sfmt_t fmt, int index) {
    switch (fmt) {
        case SFMT_S16: return (double)((const int16_t*)buf)[index];
        case SFMT_F16: return (double)((const float*)buf)[index];
        case SFMT_FLT: return (double)((const float*)buf)[index] * 32767.0;
        case SFMT_S24: return (double)((const int32_t*)buf)[index] / 256.0;
        case SFMT_S32: return (double)((const int32_t*)buf)[index] / 65536.0;
        default: return 0.0;
    }
}

static double clamp16d(double value) {
    if (value > 32767.0) return 32767.0;
    if (value < -32768.0) return -32768.0;
    return value;
}

static void write_sample(void* buf, sfmt_t fmt, int index, double value) {
    switch (fmt) {
        case SFMT_S16: {
            value = clamp16d(value);
            ((int16_t*)buf)[index] = (int16_t)(value >= 0.0 ? value + 0.5 : value - 0.5);
            break;
        }
        case SFMT_F16:
            ((float*)buf)[index] = (float)clamp16d(value);
            break;
        case SFMT_FLT:
            ((float*)buf)[index] = (float)(clamp16d(value) / 32767.0);
            break;
        case SFMT_S24: {
            value = clamp16d(value);
            int32_t v = (int32_t)(value >= 0.0 ? value + 0.5 : value - 0.5);
            ((int32_t*)buf)[index] = v << 8;
            break;
        }
        case SFMT_S32: {
            double v32 = value * 65536.0;
            if (v32 > 2147483647.0) v32 = 2147483647.0;
            if (v32 < -2147483648.0) v32 = -2147483648.0;
            ((int32_t*)buf)[index] = (int32_t)(v32 >= 0.0 ? v32 + 0.5 : v32 - 0.5);
            break;
        }
        default:
            break;
    }
}

/* ------------------------------------------------------------------------- */
/* per-leaf decode state                                                     */
/* ------------------------------------------------------------------------- */

void segmented_rate_reset(segmented_layout_data* data) {
    segmented_rate_t* sr = data->rate_info;
    if (!sr) return;

    int sample_size = sfmt_get_sample_size(data->fmt);
    for (int i = 0; i < sr->leaf_count; i++) {
        sr->native_pos[i] = 0;
        sr->have_last[i] = 0;
    }
    sr->buf_owner = -1;
    sr->buf_start = 0;
    sr->buf_count = 0;
    sr->current_leaf = 0;
    sr->current_out = 0;
    if (sr->last_cache)
        memset(sr->last_cache, 0, (size_t)sr->leaf_count * sr->buffer_channels * sample_size);
}

static void cache_last_frame(segmented_rate_t* sr, segmented_layout_data* data, int leaf) {
    int ch = sr->leaf_channels[leaf];
    int size = sfmt_get_sample_size(data->fmt);
    const uint8_t* src = (const uint8_t*)sr->block_buf;
    src += (size_t)(sr->buf_count - 1) * ch * size;
    uint8_t* dst = (uint8_t*)sr->last_cache;
    dst += (size_t)leaf * sr->buffer_channels * size;
    memcpy(dst, src, (size_t)ch * size);
    sr->have_last[leaf] = 1;
}

/* really decode the leaf substream until native frame p is available */
static void ensure_native_frame(segmented_rate_t* sr, segmented_layout_data* data, int leaf, int32_t p, sfmt_t fmt) {
    VGMSTREAM* vs = sr->leaves[leaf];
    int32_t ni = sr->native_samples[leaf];
    if (p >= ni) p = ni - 1;

    /* current block already covers p */
    if (sr->buf_owner == leaf && p >= sr->buf_start && p < sr->buf_start + sr->buf_count)
        return;

    /* p is the final frame cached for this leaf */
    if (sr->have_last[leaf] && p == sr->native_pos[leaf] - 1)
        return;

    /* reposition the real substream whenever its decode cursor doesn't match
     * (seeks nested layouts/decoders too; keeps repeated references to the
     * same substream independent, and restarts after a backward jump) */
    if (p != vs->current_sample) {
        seek_vgmstream(vs, p);
        sr->native_pos[leaf] = p;
        sr->have_last[leaf] = 0;
    }
    sr->buf_owner = -1;

    /* decode a fixed-size block of native (post-mix) frames */
    int32_t todo = ni - sr->native_pos[leaf];
    if (todo > SEGMENTED_RATE_BLOCK_SAMPLES) todo = SEGMENTED_RATE_BLOCK_SAMPLES;
    int32_t need = p - sr->native_pos[leaf] + 1;
    if (need > todo) todo = need;

    int out_ch = sr->leaf_channels[leaf];

    sbuf_t ssrc;
    sbuf_init(&ssrc, fmt, sr->block_buf, todo, out_ch);
    while (ssrc.filled < todo) {
        rc_t rc = render_main(&ssrc, vs);
        if (rc < 0 || ssrc.filled == 0) {
            VGM_LOG("SEGMENTED RATE: substream decode fail\n");
            sbuf_silence_rest(&ssrc);
            break;
        }
    }

    sr->buf_owner = leaf;
    sr->buf_start = sr->native_pos[leaf];
    sr->buf_count = ssrc.filled;
    sr->native_pos[leaf] += ssrc.filled;
    cache_last_frame(sr, data, leaf);
}

static double get_frame_sample(segmented_rate_t* sr, segmented_layout_data* data,
        int leaf, int32_t p, int ch, sfmt_t fmt) {
    int32_t ni = sr->native_samples[leaf];
    if (p >= ni) p = ni - 1;
    if (p < 0) p = 0;

    if (sr->buf_owner == leaf && p >= sr->buf_start && p < sr->buf_start + sr->buf_count) {
        int idx = (p - sr->buf_start) * sr->leaf_channels[leaf] + ch;
        return read_sample(sr->block_buf, fmt, idx);
    }
    if (sr->have_last[leaf] && p == sr->native_pos[leaf] - 1) {
        const uint8_t* dst = (const uint8_t*)sr->last_cache;
        dst += (size_t)leaf * sr->buffer_channels * sfmt_get_sample_size(data->fmt);
        return read_sample(dst, fmt, ch);
    }

    ensure_native_frame(sr, data, leaf, p, fmt);

    if (sr->buf_owner == leaf && p >= sr->buf_start && p < sr->buf_start + sr->buf_count) {
        int idx = (p - sr->buf_start) * sr->leaf_channels[leaf] + ch;
        return read_sample(sr->block_buf, fmt, idx);
    }
    const uint8_t* dst = (const uint8_t*)sr->last_cache;
    dst += (size_t)leaf * sr->buffer_channels * sfmt_get_sample_size(data->fmt);
    return read_sample(dst, fmt, ch);
}

/* ------------------------------------------------------------------------- */
/* rendering                                                                 */
/* ------------------------------------------------------------------------- */

rc_t segmented_rate_render(sbuf_t* sbuf, VGMSTREAM* vgmstream, int32_t out_pos, int samples) {
    segmented_layout_data* data = vgmstream->layout_data;
    segmented_rate_t* sr = data->rate_info;
    if (!sr) return RC_LAYOUT_ERROR;

    sfmt_t fmt = data->fmt;
    int32_t k = out_pos;
    int32_t end = out_pos + samples;
    int produced_total = 0;

    while (k < end) {
        int leaf = segmented_rate_find_leaf(sr, k);
        int32_t leaf_end = sr->out_end[leaf];
        int32_t run_end = end;
        if (run_end > leaf_end) run_end = leaf_end;

        int leaf_ch = sr->leaf_channels[leaf];

        sbuf_t sout;
        sbuf_init(&sout, fmt, sr->out_buf, SEGMENTED_RATE_BLOCK_SAMPLES, leaf_ch);

        while (k < run_end && sout.filled < SEGMENTED_RATE_BLOCK_SAMPLES) {
            int32_t p;
            int64_t frac_num, frac_den;
            segmented_rate_native_pos(sr, leaf, k, &p, &frac_num, &frac_den);

            /* right neighbour stays inside the segment */
            int32_t q = p + 1;
            if (q >= sr->native_samples[leaf])
                q = sr->native_samples[leaf] - 1;

            for (int c = 0; c < leaf_ch; c++) {
                double a = get_frame_sample(sr, data, leaf, p, c, fmt);
                double b = (q == p) ? a : get_frame_sample(sr, data, leaf, q, c, fmt);
                double v = a + (b - a) * ((double)frac_num / (double)frac_den);
                write_sample(sr->out_buf, fmt, sout.filled * leaf_ch + c, v);
            }
            sout.filled++;
            k++;
        }

        /* channel-count differences keep using the existing sbuf/mixing path */
        sbuf_copy_segments(sbuf, &sout, sout.filled);
        produced_total += sout.filled;
        sr->current_out = k;
    }

    vgmstream->current_sample = k;
    int last_leaf = segmented_rate_find_leaf(sr, k < sr->total_samples ? k : sr->total_samples - 1);
    vgmstream->samples_into_block = k - sr->out_start[last_leaf];

    return produced_total == samples ? RC_RENDER_OK : RC_LAYOUT_ERROR;
}

/* ------------------------------------------------------------------------- */
/* seek / reset                                                              */
/* ------------------------------------------------------------------------- */

void segmented_rate_seek(VGMSTREAM* vgmstream, int32_t out_pos) {
    segmented_layout_data* data = vgmstream->layout_data;
    segmented_rate_t* sr = data->rate_info;
    if (!sr) return;

    if (out_pos < 0) out_pos = 0;
    if (out_pos > sr->total_samples) out_pos = sr->total_samples;

    /* clear every leaf occurrence's own state (repeated refs stay separate) */
    for (int i = 0; i < sr->leaf_count; i++) {
        sr->native_pos[i] = 0;
        sr->have_last[i] = 0;
    }
    sr->buf_owner = -1;
    sr->buf_count = 0;
    sr->current_out = out_pos;

    if (out_pos >= sr->total_samples) {
        sr->current_leaf = sr->leaf_count - 1;
        return;
    }

    int leaf = segmented_rate_find_leaf(sr, out_pos);
    sr->current_leaf = leaf;

    int32_t p;
    int64_t fn, fd;
    segmented_rate_native_pos(sr, leaf, out_pos, &p, &fn, &fd);
    if (p >= sr->native_samples[leaf]) p = sr->native_samples[leaf] - 1;

    /* really reposition the substream rather than just moving the parent cursor */
    seek_vgmstream(sr->leaves[leaf], p);
    sr->native_pos[leaf] = p;
    sr->have_last[leaf] = 0;
    sr->buf_owner = -1;

    /* a seek landing inside the loop region never crossed loop_start, so the
     * loop-start state (hit_loop/loop_current_sample) must be armed explicitly;
     * decode_do_loop at current==loop_start performs exactly that bookkeeping */
    if (vgmstream->loop_flag && !vgmstream->hit_loop
            && out_pos > vgmstream->loop_start_sample && out_pos < vgmstream->loop_end_sample) {
        int32_t saved = vgmstream->current_sample;
        vgmstream->current_sample = vgmstream->loop_start_sample;
        decode_do_loop(vgmstream); /* arms loop state, returns false at loop start */
        vgmstream->current_sample = saved;
    }
}

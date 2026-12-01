#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "layout.h"
#include "../vgmstream.h"
#include "../base/seek.h"
#include "../base/decode.h"
#include "../base/mixing.h"
#include "../base/mixer.h"
#include "../base/play_state.h"
#include "../base/render.h"

#define VGMSTREAM_MAX_SEGMENTS 1024
#define VGMSTREAM_SEGMENT_SAMPLE_BUFFER 8192

/* Frames decoded per refill of the fixed window for the mixed-rates path. Independent of the
 * number of segments or song length, so memory is O(window * channels). */
#define SEGMENTED_RATE_WINDOW 1024


/*****************************************************************************/
/* TIME MODEL                                                                */
/*****************************************************************************/

/* Rates are small ints (<= 192000) so lcm stays well within int64. */
static int64_t gcd_i64(int64_t a, int64_t b) {
    while (b) {
        int64_t t = a % b;
        a = b;
        b = t;
    }
    return a < 0 ? -a : a;
}

static int64_t lcm_i64(int64_t a, int64_t b) {
    if (a <= 0 || b <= 0)
        return 0;
    return (a / gcd_i64(a, b)) * b;
}

/* ceil(a / b) for b > 0, sign-aware */
static int64_t ceil_div_i64(int64_t a, int64_t b) {
    if (a >= 0)
        return (a + b - 1) / b;
    return -((-a) / b);
}

/* rates allowed to be combined across a segmented layout */
static bool rate_supported(int32_t rate) {
    switch (rate) {
        case 8000:
        case 11025:
        case 16000:
        case 22050:
        case 24000:
        case 32000:
        case 44100:
        case 48000:
        case 96000:
            return true;
        default:
            return false;
    }
}

/* Nested segmented streams without their own trim/pad/loop/config can be unfolded into their
 * leaves, so grouping vs flattening never re-rounds lengths or double-resamples. Group-level
 * mixing/resampling is not unfoldable (it applies to the nested stream as a whole). */
static bool leaf_unfoldable(VGMSTREAM* vs) {
    if (vs->layout_type != layout_segmented || !vs->layout_data)
        return false;
    if (vs->config_enabled || vs->config.config_set)
        return false;

    play_state_t* ps = &vs->pstate;
    if (ps->trim_begin_duration || ps->pad_begin_duration ||
        ps->fade_duration || ps->pad_end_duration || ps->body_duration != 0)
        return false;

    /* group-level mixer ops / resample belong to the nested stream's own output */
    if (mixer_is_chain_active(vs->mixer) || mixer_is_resample_active(vs->mixer))
        return false;

    /* use the saved original loop flag: the outer setup disables child loops before leaves are
     * collected, but a stream that originally looped isn't safe to unfold */
    bool was_looped = vs->loop_flag;
    if (vs->start_vgmstream)
        was_looped = ((VGMSTREAM*)vs->start_vgmstream)->loop_flag;
    if (was_looped)
        return false;

    return ((segmented_layout_data*)vs->layout_data)->timeline_valid;
}

static bool reserve_leaves(segmented_layout_data* data, int extra) {
    if (data->leaf_count + extra <= data->leaf_max)
        return true;

    int new_max = data->leaf_max ? data->leaf_max * 2 : 8;
    while (new_max < data->leaf_count + extra)
        new_max *= 2;

    segmented_leaf_t* leaves = realloc(data->leaves, sizeof(segmented_leaf_t) * new_max);
    if (!leaves)
        return false;

    data->leaves = leaves;
    data->leaf_max = new_max;
    return true;
}

/* Effective output rate of a leaf: a leaf may resample itself (TXTP #H), in which case its
 * rendered frames are at `mixing_get_output_sample_rate()`. Otherwise it uses its native rate.
 * (Same-rate layouts never consult this for playback; they keep the legacy path.) */
static int32_t leaf_output_rate(VGMSTREAM* vs) {
    int rate = mixing_get_output_sample_rate(vs);
    if (rate > 0)
        return rate;
    return vs->sample_rate;
}

/* Effective output length of a leaf. vgmstream_get_samples already accounts for play config and
 * its resampling; a bare leaf resampler (no play config) shortens the decode by its ratio too. */
static int32_t leaf_output_samples(VGMSTREAM* vs) {
    int32_t samples = vgmstream_get_samples(vs);
    double ratio = mixing_get_resample_ratio(vs);
    if (ratio > 0 && !(vs->config_enabled && vs->config.config_set))
        samples = (int32_t)(samples / ratio);
    return samples;
}

static bool add_leaf(segmented_layout_data* data, VGMSTREAM* vs, int segment_index) {
    if (!reserve_leaves(data, 1))
        return false;

    segmented_leaf_t* leaf = &data->leaves[data->leaf_count];
    memset(leaf, 0, sizeof(*leaf));

    leaf->vs = vs;
    leaf->num_samples = leaf_output_samples(vs);
    leaf->sample_rate = leaf_output_rate(vs);
    leaf->segment_index = segment_index;
    mixing_info(vs, NULL, &leaf->channels);

    if (leaf->num_samples <= 0 || leaf->sample_rate <= 0)
        return false;

    data->leaf_count++;
    return true;
}

static bool add_segment_leaves(segmented_layout_data* data, int segment_index) {
    VGMSTREAM* vs = data->segments[segment_index];

    if (leaf_unfoldable(vs)) {
        segmented_layout_data* inner = vs->layout_data;
        for (int i = 0; i < inner->leaf_count; i++) {
            if (!reserve_leaves(data, 1))
                return false;
            segmented_leaf_t leaf = inner->leaves[i];
            leaf.segment_index = segment_index;
            data->leaves[data->leaf_count++] = leaf;
        }
        return true;
    }

    return add_leaf(data, vs, segment_index);
}

/* Build the shared rational timeline from the collected leaves. Output frame k of leaf i is at
 * local position u = ri*(k/R - Ti) as an exact rational, with Ti = start_num/time_den. */
static bool setup_timeline(segmented_layout_data* data) {
    int64_t den = 1;
    int64_t total_num = 0;
    int32_t max_rate = 0;
    bool mixed = false;

    if (!data || data->leaf_count <= 0)
        return false;

    for (int i = 0; i < data->leaf_count; i++) {
        int32_t rate = data->leaves[i].sample_rate;
        den = lcm_i64(den, rate);
        if (den <= 0 || den > INT64_MAX / 4)
            return false;
        if (max_rate < rate)
            max_rate = rate;
        if (i > 0 && rate != data->leaves[0].sample_rate)
            mixed = true;
    }

    /* mixed rates are only supported for a known set; same-rate layouts keep working for any
     * rate via the legacy path (no resampling), preserving their original output */
    if (mixed) {
        for (int i = 0; i < data->leaf_count; i++) {
            if (!rate_supported(data->leaves[i].sample_rate)) {
                VGM_LOG("SEGMENTED: unsupported mixed sample rate %i\n", data->leaves[i].sample_rate);
                return false;
            }
        }
        /* lcm of supported rates is bounded enough for the exact fraction math */
        if (den > INT64_MAX / (4 * VGMSTREAM_MAX_SAMPLE_RATE))
            return false;
    }

    data->time_den = den;
    data->output_sample_rate = max_rate;
    data->mixed_rates = mixed;

    for (int i = 0; i < data->leaf_count; i++) {
        segmented_leaf_t* leaf = &data->leaves[i];
        int64_t rate = leaf->sample_rate;
        if (den % rate != 0)
            return false;

        leaf->rate_scale = den / rate;
        leaf->start_num = total_num;
        leaf->start_frame = ceil_div_i64((int64_t)max_rate * leaf->start_num, den);
        leaf->start_frac_num = leaf->start_frame * den - (int64_t)max_rate * leaf->start_num;

        if ((int64_t)leaf->num_samples > (INT64_MAX / 4) / leaf->rate_scale)
            return false;
        int64_t add = (int64_t)leaf->num_samples * leaf->rate_scale;
        if (total_num > (INT64_MAX / 4) - add)
            return false;
        total_num += add;
    }
    data->total_time_num = total_num;

    /* total frames must fit int32 samples; compare via division to avoid overflow */
    if (total_num > ((int64_t)VGMSTREAM_MAX_NUM_SAMPLES * den) / max_rate)
        return false;
    data->timeline_samples = (int32_t)ceil_div_i64((int64_t)max_rate * total_num, den);

    data->timeline_valid = true;
    return true;
}

/* first output frame of direct segment `segment_index` (or total samples past the end) */
int32_t timeline_boundary_segmented(segmented_layout_data* data, int segment_index) {
    if (!data || !data->timeline_valid)
        return 0;
    if (segment_index <= 0)
        return 0;
    if (segment_index >= data->segment_count)
        return data->timeline_samples;

    for (int i = 0; i < data->leaf_count; i++) {
        if (data->leaves[i].segment_index == segment_index)
            return (int32_t)data->leaves[i].start_frame;
    }
    return data->timeline_samples;
}

int32_t timeline_samples_segmented(segmented_layout_data* data) {
    if (!data || !data->timeline_valid)
        return 0;
    return data->timeline_samples;
}

/* Convert a native sample offset inside direct segment `segment_index` to an output frame:
 * Ti = segment start, u = offset, frame = ceil(R*(Ti + offset/ri)). Used by loop_mode=keep. */
int32_t timeline_native_to_frame_segmented(segmented_layout_data* data, int segment_index, int32_t native_sample) {
    if (!data || !data->timeline_valid)
        return native_sample;
    if (segment_index < 0 || segment_index >= data->segment_count)
        return native_sample;

    int64_t start_num = data->segment_start_num[segment_index];
    int64_t scale = data->segment_rate_scale[segment_index];
    int64_t R = data->output_sample_rate;

    /* time numerator in 1/den units: start + offset/rate */
    int64_t num = start_num + (int64_t)native_sample * scale;
    return (int32_t)ceil_div_i64(R * num, data->time_den);
}

/* leaf whose output-frame range contains output_frame; -1 past the last leaf */
int32_t timeline_leaf_at_segmented(segmented_layout_data* data, int64_t output_frame) {
    if (!data || !data->timeline_valid || output_frame < 0)
        return -1;

    int lo = 0, hi = data->leaf_count - 1;
    int best = -1;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        if (data->leaves[mid].start_frame <= output_frame) {
            best = mid;
            lo = mid + 1;
        }
        else {
            hi = mid - 1;
        }
    }
    return best;
}


/*****************************************************************************/
/* MIXED-RATE WINDOW                                                         */
/*****************************************************************************/

/* u for output frame k of leaf: u = ri*(k - start_frame)/R + ri*start_frac_num/(den*R).
 * Split to keep every intermediate within int64: returns floor(u) and fractional numerator over
 * the denominator R*den. */
static void leaf_local_pos(const segmented_layout_data* data, const segmented_leaf_t* leaf, int64_t k,
        int64_t* p_floor, int64_t* p_frac) {
    int64_t R = data->output_sample_rate;
    int64_t rate = leaf->sample_rate;
    int64_t rel = k - leaf->start_frame;

    /* integral part of rate*rel/R, plus remainder folded into the fraction */
    int64_t whole = (rate * rel) / R;
    int64_t rem_a = (rate * rel) % R;

    int64_t frac_num = rem_a * data->time_den + rate * leaf->start_frac_num;
    int64_t div = R * data->time_den;

    int64_t extra = frac_num / div;
    int64_t rem = frac_num % div;
    if (rem < 0) {
        extra -= 1;
        rem += div;
    }

    *p_floor = whole + extra;
    *p_frac = rem;
}

static float window_read(const segmented_layout_data* data, int ch, int64_t pos) {
    int64_t offset = pos - data->cache_start;
    if (offset < 0)
        offset = 0;
    if (offset >= data->cache_frames)
        offset = data->cache_frames - 1;
    if (data->cache_frames <= 0)
        return 0.0f;
    return data->native_buf[(size_t)(offset * data->output_channels + ch)];
}

/* Interpolated value for output frame k; right neighbor clamped to Ni-1 (never mixes segments). */
static double interpolate_frame(segmented_layout_data* data, const segmented_leaf_t* leaf, int ch, int64_t k) {
    int64_t ip, rem, div = (int64_t)data->output_sample_rate * data->time_den;
    leaf_local_pos(data, leaf, k, &ip, &rem);

    int64_t p0 = ip;
    int64_t p1 = ip + 1;
    int64_t max_pos = (int64_t)leaf->num_samples - 1;
    if (p0 < 0) p0 = 0;
    if (p0 > max_pos) p0 = max_pos;
    if (p1 < 0) p1 = 0;
    if (p1 > max_pos) p1 = max_pos;

    double mu = (double)rem / (double)div;
    double y0 = window_read(data, ch, p0);
    double y1 = window_read(data, ch, p1);
    return y0 + (y1 - y0) * mu;
}

/* Normalize one interleaved frame of `channels` channels into the float window. Uses the
 * existing sbuf copy helpers (the same conversion the legacy segment path uses): matching channel
 * counts go through the plain copy matrix, mismatches go through sbuf_copy_segments, which zero-
 * fills then copies (missing channels silence, extra channels dropped). */
static void store_frame(segmented_layout_data* data, sfmt_t fmt, int channels, void* base,
        int64_t sample_index, int64_t frame_index) {
    sbuf_t ssrc;
    sbuf_t sdst;
    uint8_t* frame = (uint8_t*)base + sample_index * channels * sfmt_get_sample_size(fmt);

    sbuf_init(&ssrc, fmt, frame, 1, channels);
    ssrc.filled = 1;

    /* target is the float window row, output_channels wide */
    sbuf_init_flt(&sdst, data->native_buf + (size_t)frame_index * data->output_channels,
            1, data->output_channels);
    sdst.filled = 0;

    sbuf_copy_segments(&sdst, &ssrc, 1);
}

/* Decode up to `frames` frames of a leaf via the normal render pipeline (the leaf's own
 * mixing/config applies), storing the normalized result into the window at frame_offset.
 * Returns frames decoded or -1. */
static int decode_leaf_frames(segmented_layout_data* data, segmented_leaf_t* leaf, int frames, int frame_offset) {
    VGMSTREAM* vs = leaf->vs;
    int total = 0;

    /* never decode past the leaf's declared native length */
    int64_t remaining = (int64_t)leaf->num_samples - data->decoder_next;
    if (remaining < frames)
        frames = (int)remaining;
    if (frames <= 0)
        return -1;

    while (total < frames) {
        sbuf_t tmp;
        int to_do = frames - total;

        /* same buffer convention as the legacy segment path: decode stride is the stream's
         * channel count, while the layout's internal buffer is sized for the max across segments */
        sfmt_t fmt = mixing_get_input_sample_type(vs);
        sbuf_init(&tmp, fmt, data->buffer, to_do, vs->channels);
        rc_t rc = render_main(&tmp, vs);
        if (rc < 0 || tmp.filled <= 0)
            break;

        int got = tmp.filled;
        if (got > to_do)
            got = to_do;

        for (int s = 0; s < got; s++)
            store_frame(data, tmp.fmt, tmp.channels, tmp.buf, s, frame_offset + total + s);
        total += got;
    }

    return total > 0 ? total : -1;
}

/* Refill the fixed window so it covers native frames [need, need_end] (both interpolation
 * neighbors). Window is at most SEGMENTED_RATE_WINDOW frames. Forward refills keep the tail of the
 * old window when needed so the left neighbor isn't lost (no per-window re-decode); backward
 * requests restart the leaf. */
static bool refill_window(segmented_layout_data* data, int leaf_index, int64_t need, int64_t need_end) {
    segmented_leaf_t* leaf = &data->leaves[leaf_index];
    VGMSTREAM* vs = leaf->vs;

    if (need < 0)
        need = 0;
    if (need_end < need)
        need_end = need;
    if (need_end > (int64_t)leaf->num_samples - 1)
        need_end = (int64_t)leaf->num_samples - 1;
    if (need > (int64_t)leaf->num_samples - 1)
        need = (int64_t)leaf->num_samples - 1;
    if (need < 0)
        need = 0;

    if (data->active_leaf != leaf_index || data->active_vs != vs) {
        data->active_leaf = leaf_index;
        data->active_vs = vs;
        data->cache_start = 0;
        data->cache_frames = 0;
        data->decoder_next = 0;
        reset_vgmstream(vs);
    }

    int64_t cache_end = data->cache_start + data->cache_frames;

    /* already covered */
    if (need >= data->cache_start && need_end < cache_end)
        return true;

    bool keep_tail = (need >= data->cache_start && need <= cache_end);
    int keep = 0;
    if (keep_tail) {
        /* preserve frames [need, cache_end) at the front of the window */
        keep = (int)(cache_end - need);
        if (keep > data->cache_frames)
            keep = data->cache_frames;
        if (keep > 0) {
            memmove(data->native_buf,
                    data->native_buf + (size_t)((need - data->cache_start) * data->output_channels),
                    (size_t)keep * data->output_channels * sizeof(float));
        }
        data->cache_start = need;
        data->cache_frames = keep;
    }
    else {
        /* backward or discontinuous: restart from the leaf start and decode through */
        reset_vgmstream(vs);
        data->decoder_next = 0;
        data->cache_start = 0;
        data->cache_frames = 0;
        keep = 0;

        while (data->decoder_next < need) {
            int chunk = (int)((need - data->decoder_next > SEGMENTED_RATE_WINDOW)
                    ? SEGMENTED_RATE_WINDOW : (need - data->decoder_next));

            sbuf_t tmp;
            sfmt_t fmt = mixing_get_input_sample_type(vs);
            sbuf_init(&tmp, fmt, data->buffer, chunk, vs->channels);
            rc_t rc = render_main(&tmp, vs);
            if (rc < 0 || tmp.filled <= 0)
                return false;
            data->decoder_next += tmp.filled;
        }
        data->cache_start = need;
    }

    /* decode as much as the fixed window can hold after the preserved overlap. Decoding resumes
     * at decoder_next (= cache_end for forward refills), so clamp by what's left there. */
    int cap = data->native_cap - keep;
    int want = cap;
    if (data->decoder_next + want > leaf->num_samples)
        want = (int)((int64_t)leaf->num_samples - data->decoder_next);
    if (want <= 0)
        return need_end < data->cache_start + data->cache_frames;

    {
        int got = decode_leaf_frames(data, leaf, want, keep);
        if (got <= 0)
            return false;

        data->cache_frames = keep + got;
        data->decoder_next += got;
    }

    return need_end < data->cache_start + data->cache_frames;
}

static int32_t clamp_pcm16(double v) {
    double scaled = v * 32767.0;
    int32_t iv = (int32_t)(scaled < 0 ? scaled - 0.5 : scaled + 0.5);
    if (iv > 32767) iv = 32767;
    if (iv < -32768) iv = -32768;
    return iv;
}

static void write_frame(sbuf_t* sbuf, int64_t out_index, int ch, double v) {
    size_t pos = (size_t)out_index * sbuf->channels + ch;
    switch (sbuf->fmt) {
        case SFMT_S16: ((int16_t*)sbuf->buf)[pos] = (int16_t)clamp_pcm16(v); break;
        case SFMT_F16: ((float*)sbuf->buf)[pos] = (float)(v * 32767.0); break;
        case SFMT_FLT: ((float*)sbuf->buf)[pos] = (float)v; break;
        case SFMT_S24: ((int32_t*)sbuf->buf)[pos] = (int32_t)(v * 8388607.0); break;
        case SFMT_S32: ((int32_t*)sbuf->buf)[pos] = (int32_t)(v * 2147483647.0); break;
        default: break;
    }
}

/* Playback on the shared output timeline. */
static rc_t render_mixed_rates(sbuf_t* sbuf, VGMSTREAM* vgmstream) {
    segmented_layout_data* data = vgmstream->layout_data;

    while (sbuf->filled < sbuf->samples) {
        if (vgmstream->loop_flag && decode_do_loop(vgmstream)) {
            /* loop start/end are output-frame positions on the same timeline */
            loop_layout_segmented(vgmstream, vgmstream->loop_current_sample);

            /* restart the window for whichever leaf owns the loop start */
            data->active_leaf = -1;
            data->active_vs = NULL;
            continue;
        }

        int64_t pos = vgmstream->current_sample;

        /* stop exactly at loop boundaries so decode_do_loop sees the output-frame positions
         * (save at loop start, wrap at loop end): same frames every loop, no drift */
        int64_t limit = data->timeline_samples;
        if (vgmstream->loop_flag) {
            if (!vgmstream->hit_loop && pos < vgmstream->loop_start_sample &&
                    vgmstream->loop_start_sample < vgmstream->loop_end_sample) {
                limit = vgmstream->loop_start_sample;
            }
            else {
                limit = vgmstream->loop_end_sample;
            }
            if (limit > data->timeline_samples)
                limit = data->timeline_samples;
        }

        if (pos >= limit) {
            if (pos >= data->timeline_samples) {
                sbuf_silence_rest(sbuf);
                vgmstream->current_sample = data->timeline_samples + 1;
            }
            break;
        }

        int leaf_index = timeline_leaf_at_segmented(data, pos);
        if (leaf_index < 0)
            break;

        segmented_leaf_t* leaf = &data->leaves[leaf_index];
        int64_t ip, rem;
        leaf_local_pos(data, leaf, pos, &ip, &rem);

        /* window must cover floor(u) and its right neighbor */
        int64_t max_pos = (int64_t)leaf->num_samples - 1;
        int64_t need = ip;
        int64_t need_end = ip + 1;
        if (need < 0) need = 0;
        if (need > max_pos) need = max_pos;
        if (need_end > max_pos) need_end = max_pos;
        if (need_end < need) need_end = need;

        if (!refill_window(data, leaf_index, need, need_end)) {
            VGM_LOG_ONCE("SEGMENTED: mixed-rate refill failed\n");
            sbuf_silence_rest(sbuf);
            vgmstream->current_sample = data->timeline_samples + 1;
            return RC_RENDER_OK;
        }

        int64_t window_end = data->cache_start + data->cache_frames;
        int64_t pos_before = pos;

        while (sbuf->filled < sbuf->samples && pos < limit) {
            if (timeline_leaf_at_segmented(data, pos) != leaf_index)
                break;

            int64_t fp, fr;
            leaf_local_pos(data, leaf, pos, &fp, &fr);
            int64_t fp_next = fp + 1;
            if (fp_next > max_pos) fp_next = max_pos;
            if (fp_next < 0) fp_next = 0;
            if (fp < 0) fp = 0;
            if (fp > max_pos) fp = max_pos;

            /* refill the window (keeping the overlapping tail) when a neighbor is outside */
            if (fp < data->cache_start || fp_next >= window_end) {
                if (!refill_window(data, leaf_index, fp, fp_next))
                    break;
                window_end = data->cache_start + data->cache_frames;
                if (fp < data->cache_start || fp_next >= window_end)
                    break; /* no progress possible */
            }

            for (int ch = 0; ch < sbuf->channels; ch++) {
                double v = interpolate_frame(data, leaf, ch, pos);
                write_frame(sbuf, sbuf->filled, ch, v);
            }
            sbuf->filled++;
            pos++;
        }

        vgmstream->current_sample = (int32_t)pos;
        vgmstream->samples_into_block = (int32_t)(pos - leaf->start_frame);

        if (pos == pos_before && sbuf->filled < sbuf->samples)
            break; /* guard against no progress */
    }

    return RC_RENDER_OK;
}


/*****************************************************************************/

/* Decodes samples for segmented streams.
 * Chains together sequential vgmstreams, for data divided into separate sections or files
 * (like one part for intro and other for loop segments, which may even use different codecs). */
rc_t render_layout_segmented(sbuf_t* sbuf, VGMSTREAM* vgmstream) {
    segmented_layout_data* data = vgmstream->layout_data;
    sbuf_t ssrc_tmp;
    sbuf_t* ssrc = &ssrc_tmp;

    /* different sample rates: play on the shared rational output timeline (resampling) */
    if (data && data->mixed_rates && data->timeline_valid)
        return render_mixed_rates(sbuf, vgmstream);

    if (data->current_segment >= data->segment_count) {
        VGM_LOG_ONCE("SEGMENT: wrong current segment\n");
        return RC_LAYOUT_ERROR;
    }

    int current_channels = 0;
    VGMSTREAM* vs = data->segments[data->current_segment];
    mixing_info(vs, NULL, &current_channels);
    int samples_this_block = vgmstream_get_samples(vs);

    while (sbuf->filled < sbuf->samples) {

        if (vgmstream->loop_flag && decode_do_loop(vgmstream)) {
            /* handle loop end to start */
            loop_layout_segmented(vgmstream, vgmstream->loop_current_sample);

            // update temp vars, since state changed in decode_do_loop > loop_layout_segmented
            vs = data->segments[data->current_segment];
            samples_this_block = vgmstream_get_samples(vs);
            mixing_info(vs, NULL, &current_channels);

            //;VGM_LOG("SEGMENTED: loop point\n");
            continue;
        }

        /* detect segment change and restart (after loop, but before decode, to allow looping to kick in) */
        if (vgmstream->samples_into_block >= samples_this_block) {
            //;VGM_LOG("SEGMENTED: next segment\n");
            data->current_segment++;

            if (data->current_segment >= data->segment_count) { /* when decoding more than num_samples */
                VGM_LOG_ONCE("SEGMENTED: reached last segment, into=%i, this=%i, curr=%i\n", vgmstream->samples_into_block, samples_this_block, data->current_segment);
                return RC_LAYOUT_ERROR;
            }

            vs = data->segments[data->current_segment];
            reset_vgmstream(vs); // in case of looping spanning multiple segments

            samples_this_block = vgmstream_get_samples(vs);
            mixing_info(vs, NULL, &current_channels);
            vgmstream->samples_into_block = 0;
            continue;
        }

        // needed for decode_do_loop
        int samples_to_do = decode_get_samples_to_do(samples_this_block, sbuf->samples, vgmstream);
        if (samples_to_do > sbuf->samples - sbuf->filled)
            samples_to_do = sbuf->samples - sbuf->filled;
        if (samples_to_do > VGMSTREAM_SEGMENT_SAMPLE_BUFFER /*&& use_internal_buffer*/) /* always for fade/etc mixes */
            samples_to_do = VGMSTREAM_SEGMENT_SAMPLE_BUFFER;

        if (samples_to_do < 0) { /* 0 is ok? */
            VGM_LOG_ONCE("SEGMENTED: wrong samples_to_do %i found\n", samples_to_do);
            return RC_LAYOUT_ERROR;
        }

        vs = data->segments[data->current_segment];

        sfmt_t segment_format = mixing_get_input_sample_type(vs);
        sbuf_init(ssrc, segment_format, data->buffer, samples_to_do, vs->channels);

        // try to use part of outbuf directly if not remixed (minioptimization) //TODO improve detection
        void* buf_filled = NULL;
        if (vgmstream->channels == data->input_channels && sbuf->fmt == segment_format && !data->mixed_channels) {
            buf_filled = sbuf_get_filled_buf(sbuf);
            ssrc->buf = buf_filled;
        }

        //TODO: buf may be smaller than samples
        /*rc_t rc =*/ render_main(ssrc, vs);

        // returned buf may have changed
        if (ssrc->buf != buf_filled) {
            sbuf_copy_segments(sbuf, ssrc, ssrc->filled);
        }
        else {
            //TODO ???
            sbuf->filled += ssrc->filled;
        }

        vgmstream->current_sample += ssrc->filled;
        vgmstream->samples_into_block += ssrc->filled;
    }

    return RC_RENDER_OK;
}


/* seeks inside the streams */
//TODO: looping doesn't work if seeking after it without setting hit-loop stuff
void seek_layout_segmented(VGMSTREAM* vgmstream, int32_t seek_sample) {
    segmented_layout_data* data = vgmstream->layout_data;
    //;VGM_LOG("SEEK [segmented]: seek_sample=%i\n", seek_sample);

    /* mixed rates: locate on the shared output timeline, then restart the owning leaf; the
     * window is rebuilt by render_mixed_rates (decoding as needed, never from a stale cursor) */
    if (data && data->mixed_rates && data->timeline_valid) {
        int leaf_index = timeline_leaf_at_segmented(data, seek_sample);
        if (leaf_index < 0) {
            vgmstream->current_sample = data->timeline_samples;
            vgmstream->samples_into_block = 0;
            return;
        }

        data->active_leaf = -1;
        data->active_vs = NULL;
        data->cache_start = 0;
        data->cache_frames = 0;
        data->decoder_next = 0;

        vgmstream->current_sample = seek_sample;
        vgmstream->samples_into_block = (int32_t)(seek_sample - data->leaves[leaf_index].start_frame);
        return;
    }

    int segment = 0;
    int total_samples = 0;
    while (total_samples < vgmstream->num_samples) {
        // should be clamped but just in case
        if (segment >= data->segment_count) {
            VGM_LOG("SEGMENTED: wrong seeking past existing segments\n");
            break;
        }
        int32_t segment_samples = vgmstream_get_samples(data->segments[segment]);

        /* find if sample falls within segment's samples */
        if (seek_sample >= total_samples && seek_sample < total_samples + segment_samples) {
            int32_t seek_relative = seek_sample - total_samples;
            //;VGM_LOG("SEEK [segmented]: found segment=%i, seek_relative=%i (total=%i, target=%i)\n", segment, seek_relative, total_samples, seek_sample);

            seek_vgmstream(data->segments[segment], seek_relative);
            data->current_segment = segment;

            vgmstream->current_sample = seek_sample;
            vgmstream->samples_into_block = seek_relative; //relative to current segment
            break;
        }

        total_samples += segment_samples;
        segment++;
    }

    // ???
    VGM_ASSERT(segment == data->segment_count, "SEGMENTED: can't find seek segment\n");
}

void loop_layout_segmented(VGMSTREAM* vgmstream, int32_t loop_sample) {
    //;VGM_LOG("SEGMENTED: loop layout at %i\n", loop_sample);
    seek_layout_segmented(vgmstream, loop_sample);
    //;VGM_LOG("SEGMENTED: loop layout done: segment=%i, into=%i\n", data->current_segment, vgmstream->samples_into_block);
}


segmented_layout_data* init_layout_segmented(int segment_count) {
    segmented_layout_data* data = NULL;

    if (segment_count <= 0 || segment_count > VGMSTREAM_MAX_SEGMENTS)
        goto fail;

    data = calloc(1, sizeof(segmented_layout_data));
    if (!data) goto fail;

    data->segments = calloc(segment_count, sizeof(VGMSTREAM*));
    if (!data->segments) goto fail;

    data->segment_count = segment_count;
    data->current_segment = 0;
    data->active_leaf = -1;

    data->segment_start_num = calloc(segment_count, sizeof(int64_t));
    data->segment_rate_scale = calloc(segment_count, sizeof(int64_t));
    if (!data->segment_start_num || !data->segment_rate_scale)
        goto fail;

    return data;
fail:
    free_layout_segmented(data);
    return NULL;
}

bool setup_layout_segmented(segmented_layout_data* data) {
    if (!data || data->segment_count == 0)
        return false;

    //TODO: simplify, do resample external (use txtp)
    int max_input_channels = 0;
    int max_output_channels = 0;
    sfmt_t max_sample_type = SFMT_NONE;
    int max_sample_rate = data->segments[0]->sample_rate;
    bool mixed_channels = false;

    /* setup each VGMSTREAM (roughly equivalent to vgmstream.c's init_vgmstream_internal stuff) */
    for (int i = 0; i < data->segment_count; i++) {
        VGMSTREAM* vs = data->segments[i];

        if (vs == NULL) {
            VGM_LOG("SEGMENTED: no vgmstream in segment %i\n", i);
            return false;
        }

        if (vs->num_samples <= 0) {
            VGM_LOG("SEGMENTED: no samples in segment %i\n", i);
            return false;
        }

        /* allow config if set for fine-tuned parts (usually TXTP only) */
        vs->config_enabled = vs->config.config_set;

        /* disable so that looping is controlled by render_layout_segmented */
        if (vs->loop_flag) {
            VGM_LOG("SEGMENTED: segment %i is looped\n", i);

            /* config allows internal loops */
            if (!vs->config_enabled) {
                vs->loop_flag = false;
            }
        }

        /* different segments may have different input or output channels (in rare cases of using ex. 2ch + 4ch) */
        int segment_input_channels, segment_output_channels;
        mixing_info(vs, &segment_input_channels, &segment_output_channels);
        if (max_input_channels < segment_input_channels)
            max_input_channels = segment_input_channels;
        if (max_output_channels < segment_output_channels)
            max_output_channels = segment_output_channels;

        if (max_sample_rate < vs->sample_rate) {
            max_sample_rate = vs->sample_rate;
        }

        //TODO simplify
        if (i > 0) {
            VGMSTREAM* vs_prev = data->segments[i-1];

            int prev_output_channels;

            mixing_info(vs_prev, NULL, &prev_output_channels);
            if (segment_output_channels != prev_output_channels) {
                mixed_channels = true;
            }

            /* differing sample rates are supported on the shared timeline (see timeline model) */
            if (vs->sample_rate != vs_prev->sample_rate) {
                VGM_LOG("SEGMENTED: segment %i has different sample rate (using timeline)\n", i);
            }
        }

        sfmt_t current_sample_type = mixing_get_input_sample_type(vs);
        if (max_sample_type < current_sample_type && max_sample_type != SFMT_FLT) //float has priority
            max_sample_type = current_sample_type;

        /* init mixing */
        mixing_setup(vs, VGMSTREAM_SEGMENT_SAMPLE_BUFFER);

        /* final setup in case the VGMSTREAM was created manually */
        setup_vgmstream(vs);
    }

    if (max_output_channels > VGMSTREAM_MAX_CHANNELS || max_input_channels > VGMSTREAM_MAX_CHANNELS)
        return false;

    // needed for codecs like FFMpeg where base vgmstream's sample type is unknown
    data->fmt = max_sample_type;
    int max_sample_size = sfmt_get_sample_size(max_sample_type);

    /* one fixed decode window, independent of segment count / song length */
    free(data->buffer);
    data->buffer = malloc(VGMSTREAM_SEGMENT_SAMPLE_BUFFER * max_input_channels * max_sample_size);
    if (!data->buffer) goto fail;

    data->input_channels = max_input_channels;
    data->output_channels = max_output_channels;
    data->mixed_channels = mixed_channels;

    /* collect leaves (unfolding nested segmented streams without their own trim/pad/loop/config) */
    free(data->leaves);
    data->leaves = NULL;
    data->leaf_count = 0;
    data->leaf_max = 0;
    for (int i = 0; i < data->segment_count; i++) {
        if (!add_segment_leaves(data, i)) {
            VGM_LOG("SEGMENTED: couldn't collect leaves\n");
            goto fail;
        }
    }
    if (!setup_timeline(data))
        goto fail;

    data->native_cap = SEGMENTED_RATE_WINDOW + 1; /* +1 for the preserved overlap frame */
    free(data->native_buf);
    data->native_buf = calloc((size_t)data->native_cap * data->output_channels, sizeof(float));
    if (!data->native_buf) goto fail;

    /* per-direct-segment boundaries for allocate_segmented_vgmstream loop conversion. Loop keep
     * offsets are in the segment's own decoded frames, so the rate used here is its native
     * rate (resampling of a whole segment isn't a keep-loop case). */
    for (int i = 0; i < data->segment_count; i++) {
        int32_t rate = data->segments[i]->sample_rate;
        data->segment_rate_scale[i] = (rate > 0) ? data->time_den / rate : 0;
        data->segment_start_num[i] = 0;
        for (int j = 0; j < data->leaf_count; j++) {
            if (data->leaves[j].segment_index == i) {
                data->segment_start_num[i] = data->leaves[j].start_num;
                break;
            }
        }
    }

    return true;
fail:
    return false; /* caller is expected to free */
}

void free_layout_segmented(segmented_layout_data* data) {
    if (!data)
        return;

    for (int i = 0; i < data->segment_count; i++) {
        bool is_repeat = false;

        /* segments are allowed to be repeated so don't close the same thing twice */
        for (int j = 0; j < i; j++) {
            if (data->segments[i] == data->segments[j]) {
                is_repeat = true;
                break;
            }
        }

        if (is_repeat)
            continue;
        close_vgmstream(data->segments[i]);
    }
    free(data->segments);
    free(data->buffer);
    free(data->leaves);
    free(data->native_buf);
    free(data->segment_start_num);
    free(data->segment_rate_scale);
    free(data);
}

void reset_layout_segmented(segmented_layout_data* data) {
    if (!data)
        return;

    for (int i = 0; i < data->segment_count; i++) {
        reset_vgmstream(data->segments[i]);
    }

    data->current_segment = 0;
    data->active_leaf = -1;
    data->active_vs = NULL;
    data->cache_start = 0;
    data->cache_frames = 0;
    data->decoder_next = 0;
}

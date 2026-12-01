#ifndef _LAYOUT_H_
#define _LAYOUT_H_

#include "../streamtypes.h"
#include "../vgmstream.h"
#include "../util/reader_sf.h"
#include "../util/log.h"
#include "../base/sbuf.h"
#include "../base/rc.h"


/* basic layouts */
rc_t render_layout_flat(sbuf_t* sbuf, VGMSTREAM* vgmstream);

rc_t render_layout_interleave(sbuf_t* sbuf, VGMSTREAM* vgmstream);


/* segmented layout */
/* for files made of "continuous" segments, one per section of a song (using a complete sub-VGMSTREAM) */

/* A leaf is one independently decoded piece on the common output timeline. Normally it's one
 * direct segment, but a nested segmented VGMSTREAM without trims/pads/loops/config can be
 * unfolded into its own leaves so grouping and flattening produce the same samples (and mixed
 * sample rates get a single resampling step).
 *
 * Time is kept as exact rationals on a shared denominator (data->time_den):
 *   leaf i starts at start_num / time_den seconds, has num_samples native frames at sample_rate,
 *   and occupies output frames [ceil(R*start_num/den), ceil(R*(start_num+num_samples*den/rate)/den)).
 * Output rate R is the max leaf rate. Integer output frame k maps into a leaf as
 *   u = rate * (k/R - start_num/den)
 * and is linearly interpolated between floor(u) and its right neighbor (clamped to the leaf).
 * Same-rate layouts keep using the original path, so their audio/length/seek/loops are unchanged. */
typedef struct {
    VGMSTREAM* vs;          // decoded stream for this leaf
    int32_t num_samples;    // Ni: native playable frames (vgmstream_get_samples result)
    int32_t sample_rate;    // ri: effective output rate of this leaf
    int32_t channels;       // output channels (after the leaf's own mixing)
    int32_t segment_index;  // direct segment that owns this leaf (for loop boundaries)
    int64_t start_num;      // Ti numerator, in 1/time_den units
    int64_t start_frame;    // ceil(R*Ti): first output frame of this leaf
    int64_t rate_scale;     // time_den / sample_rate
    int64_t start_frac_num; // start_frame*time_den - R*start_num, in [0, time_den)
} segmented_leaf_t;

typedef struct {
    int segment_count;
    VGMSTREAM** segments;
    int current_segment;
    void* buffer;
    int input_channels;     // internal buffer channels
    int output_channels;    // resulting channels (after mixing, if applied)
    bool mixed_channels;    // segments have different number of channels //TODO remove
    sfmt_t fmt;

    /* common output timeline (see segmented_leaf_t) */
    bool timeline_valid;
    bool mixed_rates;       // segments use different sample rates (resampling active)
    int32_t output_sample_rate; // R, max leaf rate
    int64_t time_den;       // shared time denominator (lcm of rates, or the single rate)
    int64_t total_time_num; // total duration numerator, in 1/time_den units
    int32_t timeline_samples; // output frames: ceil(R*total_time_num/time_den)
    segmented_leaf_t* leaves;
    int leaf_count;
    int leaf_max;

    /* per direct-segment boundary info (loop_start_segment/loop_end_segment and loop keep) */
    int64_t* segment_start_num;
    int64_t* segment_rate_scale;

    /* one fixed-size decode window, owned by the active leaf (not per-segment audio cache) */
    float* native_buf;      // normalized samples, interleaved, output_channels stride
    int native_cap;         // frames in native_buf
    int active_leaf;        // index into leaves, or -1
    VGMSTREAM* active_vs;   // stream whose decoder state fills the window
    int64_t cache_start;    // first native frame in window
    int cache_frames;       // decoded frames in window
    int64_t decoder_next;   // next native frame the decoder will emit
} segmented_layout_data;

rc_t render_layout_segmented(sbuf_t* sbuf, VGMSTREAM* vgmstream);
segmented_layout_data* init_layout_segmented(int segment_count);
bool setup_layout_segmented(segmented_layout_data* data);
void free_layout_segmented(segmented_layout_data* data);
void reset_layout_segmented(segmented_layout_data* data);
void seek_layout_segmented(VGMSTREAM* vgmstream, int32_t seek_sample);
void loop_layout_segmented(VGMSTREAM* vgmstream, int32_t loop_sample);

/* helpers used by layout_utils (segment boundary -> output frame conversion) */
int32_t timeline_boundary_segmented(segmented_layout_data* data, int segment_index);
int32_t timeline_samples_segmented(segmented_layout_data* data);
int32_t timeline_leaf_at_segmented(segmented_layout_data* data, int64_t output_frame);
/* map a native sample offset inside a direct segment to an output frame (loop keep / internal loops) */
int32_t timeline_native_to_frame_segmented(segmented_layout_data* data, int segment_index, int32_t native_sample);


/* layered layout */
/* for files made of "parallel" layers, one per group of channels (using a complete sub-VGMSTREAM) */
typedef struct {
    int layer_count;
    VGMSTREAM** layers;
    void* buffer;
    int input_channels;     // internal buffer channels
    int output_channels;    // resulting channels (after mixing, if applied)
    int external_looping;   // don't loop using per-layer loops, but layout's own looping
    int curr_layer;         // helper
    sfmt_t fmt;
} layered_layout_data;

rc_t render_layout_layered(sbuf_t* sbuf, VGMSTREAM* vgmstream);
layered_layout_data* init_layout_layered(int layer_count);
bool setup_layout_layered(layered_layout_data* data);
void free_layout_layered(layered_layout_data* data);
void reset_layout_layered(layered_layout_data* data);
void seek_layout_layered(VGMSTREAM* vgmstream, int32_t seek_sample);
void loop_layout_layered(VGMSTREAM* vgmstream, int32_t loop_sample);


/* blocked layouts */
rc_t render_layout_blocked(sbuf_t* sbuf, VGMSTREAM* vgmstream);

void block_update(off_t block_offset, VGMSTREAM* vgmstream);

void block_update_ast(off_t block_ofset, VGMSTREAM* vgmstream);
void block_update_halpst(off_t block_ofset, VGMSTREAM* vgmstream);
void block_update_xa(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_ea_schl(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_ea_1snh(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_caf(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_wsi(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_str_snds(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_ws_aud(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_dec(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_vs_mh(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_mul(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_gsnd(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_vas_kceo(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_thp(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_filp(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_rage_aud(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_ea_swvr(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_adm(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_ps2_iab(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_vs_str(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_rws(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_hwas(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_ea_sns(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_awc(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_vgs(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_xwav(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_xvag_subsong(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_ea_wve_au00(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_ea_wve_ad10(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_sthd(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_hvqm4(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_xa_aiff(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_vs_square(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_vid1(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_ubi_sce(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_tt_ad(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_vas(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_cf_df(off_t block_offset, VGMSTREAM* vgmstream);
void block_update_cf_df_v5(off_t block_offset, VGMSTREAM* vgmstream);

#endif

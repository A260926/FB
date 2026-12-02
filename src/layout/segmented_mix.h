#ifndef _SEGMENTED_MIX_H_
#define _SEGMENTED_MIX_H_

/*
 * Mixed sample-rate support for the segmented layout.
 *
 * TIME UNITS
 * ----------
 * Three coordinate spaces are kept distinct:
 *   - seconds (the shared time axis, a rational number)
 *   - ticks: seconds * tick_den, where tick_den is the LCM of every leaf
 *     rate ri, so a time is stored as one exact integer instead of a
 *     double. Leaf i with Ni native frames spans Ni*(tick_den/ri) ticks;
 *     start times are integer tick sums, never accumulated in float
 *   - frames: integer sample positions, either native (in a leaf at rate
 *     ri) or output (in the parent at rate R = max(ri))
 *
 * TIMELINE
 * --------
 * All segments are placed on the one continuous time axis above.
 * For the i-th leaf segment (a flat VGMSTREAM reached by flattening nested
 * segmented layouts) with Ni native playable frames at rate ri:
 *   - its start time Ti is the sum of Nj/rj for every preceding leaf j
 *   - the parent output rate R is the maximum segment rate
 *   - the segment occupies output frames [ceil(R*Ti), ceil(R*(Ti + Ni/ri)))
 *   - the total output length is ceil(R * total_time), never a sum of
 *     per-segment rounded lengths (those can over-cover the axis)
 * Ni always comes from vgmstream_get_samples(), so trim/padding/play config
 * is honored exactly as in the same-rate path.
 *
 * POSITIONING (output frame -> native frame)
 * ------------------------------------------
 * Output frame k inside a segment maps to local native position
 *   u = ri * (k/R - Ti)
 * and is produced by linear interpolation between floor(u) and its right
 * neighbour (clamped to Ni-1); interpolation never crosses a segment
 * boundary, so the final output frame of a segment always equals its final
 * native frame. The reverse mapping (native -> output) uses ceil and is
 * shared by length calculation, segment/keep loop points, seek and reset,
 * so every operation lands on the same output phase.
 *
 * Same-rate layouts never create this structure and keep the original
 * sample-copy path (audio, length, positioning and loops unchanged).
 * Mixed-rate combinations are limited to segmented_supported_rates;
 * anything else makes setup fail explicitly rather than playing at wrong
 * speed.
 */

#include "../streamtypes.h"
#include "layout.h"

/* sample rates that may be mixed together in one segmented stream */
#define SEGMENTED_RATE_COUNT 9

/* mirrors the segmented layout's segment limit */
#define SEGMENTED_RATE_MAX_SEGMENTS 1024

/* fixed decode block; extra PCM space only grows with block size/channels */
#define SEGMENTED_RATE_BLOCK_SAMPLES 8192

extern const int segmented_supported_rates[SEGMENTED_RATE_COUNT];

bool segmented_rate_supported(int rate);
bool segmented_rate_allowed_set(const int* rates, int count);

/*
 * Timeline + runtime state for one mixed-rate segmented layout.
 * Only created when at least two distinct supported rates are found;
 * same-rate layouts keep the original sample-copy path.
 */
typedef struct segmented_rate_t {
    int output_rate;              /* R = max segment rate */
    int leaf_count;               /* number of flattened leaf segments */
    int group_count;              /* direct children of this layout */

    /* per leaf (index 0..leaf_count-1), boundary metadata only: */
    VGMSTREAM** leaves;            /* flat substreams (not owned) */
    int32_t* native_samples;       /* Ni = vgmstream_get_samples(leaf) */
    int32_t* rate;                 /* ri */
    int32_t* leaf_channels;       /* post-mix output channels of the leaf */
    int64_t* start_tick;           /* Ti * tick_den */
    int64_t* end_tick;             /* (Ti + Ni/ri) * tick_den */
    int32_t* out_start;            /* ceil(R * Ti) */
    int32_t* out_end;              /* ceil(R * (Ti + Ni/ri)) */

    /* per direct child (index 0..group_count-1), for nested keep loops: */
    int32_t* group_out_start;      /* first output frame of the child */
    int32_t* group_out_end;        /* one past the last output frame */
    int64_t* group_start_tick;     /* child start time * tick_den */
    int32_t* group_rate;           /* child's own output rate */

    int64_t tick_den;              /* common denominator (LCM of rates) */
    int32_t total_samples;         /* ceil(R * total time) */
    int buffer_channels;           /* channel count the PCM buffers are sized for */

    /* runtime state, per leaf occurrence (repeated refs stay independent): */
    int32_t* native_pos;           /* next native frame the substream decodes */
    int* have_last;                /* last_cache holds a frame for this leaf */
    int current_leaf;              /* hint for sequential playback */
    int current_out;               /* next output frame to produce */

    /* fixed-size block buffers (never cache a whole segment/song): */
    void* block_buf;               /* raw decoded native frames */
    void* out_buf;                 /* interpolated output frames */
    void* last_cache;              /* one frame per leaf (seam/right neighbour) */
    int buf_owner;                 /* leaf whose frames block_buf holds */
    int32_t buf_start;             /* native position of block_buf[0] */
    int32_t buf_count;             /* frames in block_buf */
} segmented_rate_t;

/*
 * Validate the rate set and build the shared timeline.
 * Returns NULL for same-rate layouts (original behavior applies).
 * On unsupported rate combinations *supported is set to false and NULL
 * is returned.
 */
segmented_rate_t* segmented_rate_init(segmented_layout_data* data, bool* supported);
void segmented_rate_free(segmented_rate_t* sr);

/* locate the leaf containing output frame k; returns leaf index */
int segmented_rate_find_leaf(segmented_rate_t* sr, int32_t k);

/*
 * Convert an output-frame position inside a leaf to the leaf's native
 * (fractional) frame position: u = ri * (k/R - Ti).
 * Returned as integer part plus exact fraction num/den in [0,1).
 */
void segmented_rate_native_pos(segmented_rate_t* sr, int leaf, int32_t k,
        int32_t* out_pos, int64_t* out_frac_num, int64_t* out_frac_den);

/* ceil(a / b) for non-negative a and positive b */
static inline int64_t segmented_ceil_div(int64_t a, int64_t b) {
    return (a + b - 1) / b;
}

/* leaf-native sample coordinate -> parent output frame (ceil rounded) */
int32_t segmented_rate_leaf_to_output(segmented_rate_t* sr, int leaf, int32_t local_sample);

/* direct child's native sample coordinate -> parent output frame (ceil) */
int32_t segmented_rate_map_child_sample(segmented_rate_t* sr, int child, int32_t child_sample);

/*
 * Decode mixed-rate output frames [out_pos, out_pos + samples) into sbuf.
 * Substreams are really decoded (seek + render), never served from a cached
 * copy; only fixed-size block buffers and per-segment boundary metadata are
 * used. Channel-count differences keep going through the existing
 * sbuf/mixing copy path.
 */
rc_t segmented_rate_render(sbuf_t* sbuf, VGMSTREAM* vgmstream, int32_t out_pos, int samples);

/*
 * Position every involved substream so that the next decoded output frame is
 * exactly out_pos (output coordinates of this layout). Seeks the real
 * substreams rather than just moving parent cursors.
 */
void segmented_rate_seek(VGMSTREAM* vgmstream, int32_t out_pos);

/* clear per-segment runtime state (substreams themselves are reset elsewhere) */
void segmented_rate_reset(segmented_layout_data* data);

#endif

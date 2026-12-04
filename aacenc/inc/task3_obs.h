/*
 * task3_obs.h - read-only observation points for the fixed 3.0-layout
 * (C SCE + L/R CPE) encoder path.
 *
 * The structures are populated once per complete encoded PCM frame and are
 * consumed by task_support/target_cases.c to drive the independent integer
 * ledger and the independent bit reader's spectrum cross-check.  They never
 * influence encoding decisions.
 */
#ifndef _TASK3_OBS_H_
#define _TASK3_OBS_H_

#include <stdint.h>

#define T3_OBS_CHANNELS   3
#define T3_OBS_SFB_MAX    60   /* MAX_GROUPED_SFB (4*15 vs 51) */
#define T3_OBS_FRAME      1024

typedef struct {
    int valid;                 /* 1 once a frame has been encoded */
    int frame_index;           /* count of complete PCM frames encoded */
    int adts_used;             /* 1 = ADTS access unit, 0 = raw */

    /* shared 64-bit phase budget ledger (spec formula) */
    unsigned long long phase_remainder; /* phase after the modulo step */
    int avg_bytes;             /* phase / (8*sampleRate) quotient */
    int avg_bits;              /* avg_bytes * 8 */
    int avg_floor_bits;        /* floor(bitRate*1024/sampleRate) */
    int res_cap;               /* reservoir clamp ceiling (bits) */
    int res_in;                /* reservoir entering this frame */
    int res_out;               /* reservoir after the write update */
    int frame_ceiling;         /* min(18432, avg_bits + res_in) */
    int raw_bits;              /* actual raw_data_block bits (no ADTS) */
    int total_bytes;           /* bytes handed to the caller */

    /* single shared frame tail settlement */
    int static_bits[2];        /* element fixed syntax bits (no ADTS) */
    int dyn_bits[2];           /* section+scalefactor+huffman bits */
    int elem_bits[2];          /* exact bits written per element */
    int pe[2];                 /* raw perceptual entropy demand */
    int dyn_cap[2];            /* dynamic bit cap assigned to element */
    int fill_bits;             /* fill element bits written */
    int end_bits;              /* ID_END = 3 */
    int align_bits;            /* byte alignment bits */
    int fill_payload_bytes;

    /* per-channel final quantization evidence */
    int quant_iters[T3_OBS_CHANNELS];
    int global_gain[T3_OBS_CHANNELS];
    int quant_nonzero[T3_OBS_CHANNELS];
    int quant_abssum[T3_OBS_CHANNELS];
    int window_seq[T3_OBS_CHANNELS];
    int grouping_mask[T3_OBS_CHANNELS];
    int sfb_cnt[T3_OBS_CHANNELS];
    int sfb_per_group[T3_OBS_CHANNELS];
    int max_sfb_per_group[T3_OBS_CHANNELS];
    int sfb_off[T3_OBS_CHANNELS][T3_OBS_SFB_MAX + 1];
    int ms_digest;

    /* frame-level reallocation/requantization rounds actually used */
    int redist_rounds;

    /* final quantized spectra as encoded in the bitstream */
    int16_t quant[T3_OBS_CHANNELS][T3_OBS_FRAME];
} Task3FrameStats;

/* Copy the last encoded frame's read-only observation snapshot.
 * hCodec is the VO_HANDLE returned by voGetAACEncAPI().Init.
 * Returns 0 on success, non-zero if the handle does not use the task3 path. */
int Task3GetLastStats(void *hCodec, Task3FrameStats *out);

#endif /* _TASK3_OBS_H_ */

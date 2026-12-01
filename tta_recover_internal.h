/*
 * tta_recover_internal.h
 *
 * Internal seams of the TTA recovery implementation.  The public contract
 * is tta_recover.h; this header exists so the contract tests can exercise
 * the strict frame probe directly (independent bit-built frames) and can
 * inject a test-only frame probe double for the multi-candidate planning
 * branches.  Nothing here is part of the stable API.
 */

#ifndef TTA_RECOVER_INTERNAL_H
#define TTA_RECOVER_INTERNAL_H

#include "tta_recover.h"

#include <stdint.h>
#include <stdio.h>

/* Geometry derived solely from the 22 byte TTA1 header. */
struct tr_geom {
    uint32_t format;
    uint32_t nch;        /* 1 or 2 */
    uint32_t bps;        /* 16 or 24 */
    uint32_t rate;       /* 8000..48000 */
    uint32_t samples;    /* total per-channel sample frames, > 0 */
    uint32_t depth;      /* bytes per sample: 2 or 3 */
    uint32_t std_samples;/* floor(rate * 256 / 245) */
    uint32_t last_samples;/* final frame length (== std when divisible) */
    uint32_t frame_count;/* total source frames F */
    uint64_t body_off;   /* 22 + (F + 1) * 4: after header and table */
    uint64_t file_size;
};

/* Why a strict frame probe rejected a candidate. */
enum tr_probe_reason {
    TR_REASON_NONE = 0,
    TR_REASON_SYNTAX = 1,   /* bad unary / illegal Rice parameter / overflow */
    TR_REASON_PADDING = 2,  /* nonzero high zero-padding bits */
    TR_REASON_CRC = 3,      /* frame CRC32 mismatch */
    TR_REASON_TRUNC = 4     /* unexpected EOF while reading the frame */
};

/* Outcome of one frame probe. */
struct tr_probe_result {
    int valid;               /* 1 only when the whole frame check passed */
    int reason;              /* enum tr_probe_reason when !valid */
    uint64_t next_off;       /* absolute offset just past the frame CRC */
    uint64_t frame_bytes;    /* physical frame size including the 4 CRC bytes */
    uint64_t coded_bits;     /* Rice payload bits consumed (information) */
};

/* Probe return codes (negative values mirror TTA_RECOVER_* fatal codes). */
enum tr_probe_status {
    TR_PROBE_INVALID = 0,    /* frame rejected (result.reason explains) */
    TR_PROBE_VALID = 1,      /* complete frame check succeeded */
    TR_PROBE_LIMIT = TTA_RECOVER_LIMIT,
    TR_PROBE_IO = TTA_RECOVER_IO,
    TR_PROBE_NOMEM = TTA_RECOVER_NOMEM
};

/*
 * Frame probe callback.  It must parse exactly exp_samples sample frames
 * (each with g->nch interleaved Rice symbol streams, Rice state reset for
 * the frame), verify zero padding and the trailing LE CRC32, and report
 * the next frame offset.  Work charged by the probe is added to *work;
 * probes may abort with TR_PROBE_LIMIT once *work exceeds work_cap.
 *
 * The real implementation is tr_real_probe_frame(); tests may supply a
 * scripted double.
 */
typedef int (*tr_probe_fn)(void *ctx, FILE *input, const struct tr_geom *g,
                           uint32_t src_index, uint64_t start,
                           uint32_t exp_samples,
                           uint64_t *work, uint64_t work_cap,
                           struct tr_probe_result *result);

/* Strict Rice + padding + CRC frame probe over a seekable FILE*. */
int tr_real_probe_frame(void *ctx, FILE *input, const struct tr_geom *g,
                        uint32_t src_index, uint64_t start,
                        uint32_t exp_samples,
                        uint64_t *work, uint64_t work_cap,
                        struct tr_probe_result *result);

/* Read and validate the 22 byte header (including its CRC); seek to 0 first. */
int tr_read_geometry(FILE *input, struct tr_geom *g);

/* Expected sample-frame count for source frame index i. */
uint32_t tr_expected_samples(const struct tr_geom *g, uint32_t frame_index);

/* Standard TTA CRC32 (init/xorout 0xffffffff) over a byte range. */
uint32_t tr_crc32_bytes(const uint8_t *data, size_t len, uint32_t crc);

/* One entry of the planned frame map. */
struct tr_slot {
    uint32_t index;       /* source frame index */
    uint32_t samples;     /* sample frames in this frame */
    uint64_t start;      /* absolute frame start (GOOD slots) */
    uint64_t length;     /* physical frame bytes including CRC (GOOD) */
};

enum tr_plan_kind {
    TR_PLAN_NONE = 0,
    TR_PLAN_CLEAN = 1,       /* every source frame verified to EOF */
    TR_PLAN_RECOVERED = 2    /* exactly one internal frame lost */
};

struct tr_plan {
    enum tr_plan_kind kind;
    struct tr_slot *slots;   /* frame_count entries */
    uint32_t frame_count;
    uint32_t lost_index;     /* UINT32_MAX for a clean plan */
    uint64_t skipped_bytes; /* winner_start - b */
};

void tr_plan_free(struct tr_plan *plan);

/*
 * Run the discovery + uniqueness planning using the supplied probe.
 * Always fills *report with the counters actually accumulated (even on
 * failure, so test doubles and budget tests can inspect partial counts).
 * Returns TTA_RECOVER_OK or a negative TTA_RECOVER_* code.  On OK the plan
 * owns a slots array that must be released with tr_plan_free().
 */
int tr_plan_run(FILE *input, const struct tr_geom *g,
                const struct tta_recover_limits *limits,
                tr_probe_fn probe, void *probe_ctx,
                struct tr_plan *plan, struct tta_recover_report *report);

#endif /* TTA_RECOVER_INTERNAL_H */

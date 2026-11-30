/*
Copyright (c) 2015, Cisco Systems
All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

* Redistributions of source code must retain the above copyright notice, this
  list of conditions and the following disclaimer.

* Redistributions in binary form must reproduce the above copyright notice, this
  list of conditions and the following disclaimer in the documentation and/or
  other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

#ifndef _THOR_IBC_H_
#define _THOR_IBC_H_

#include <stdint.h>
#include <stddef.h>

/* The new sequence format starts with these eight literal ASCII bytes.  Old
   streams are unprefixed and keep their original layout. */
#define THOR_IBC_PREFIX "THORIBC1"
#define THOR_IBC_PREFIX_BYTES 8

/* Block modes as stored in block_param / the observation callback.  These are
   numerically identical to block_mode_t, with copy appended for observers. */
#define THOR_IBC_OBS_SKIP 0
#define THOR_IBC_OBS_INTRA 1
#define THOR_IBC_OBS_INTER 2
#define THOR_IBC_OBS_BIPRED 3
#define THOR_IBC_OBS_MERGE 4
#define THOR_IBC_OBS_IBC 5

typedef struct thor_ibc_plane {
  const uint8_t *samples;         /* plane origin, no padding */
  const uint8_t *available;       /* one byte per sample, nonzero = committed */
  ptrdiff_t stride;               /* bytes per row of samples */
  ptrdiff_t available_stride;     /* bytes per row of available */
  int width, height;              /* exact valid plane dimensions */
} thor_ibc_plane;

/*
 * Predict an intra block copy of the block at (x,y) taking its source from
 * (x+dx, y+dy).  Coordinates are full-resolution luma pixels and must all be
 * even.  Chroma coordinates and sizes are halved (I420).
 *
 * Returns 0 only for a legal, non-overlapping, wholly committed source
 * rectangle in all three planes and only then writes the destination blocks.
 * Returns nonzero without changing any destination byte otherwise.
 */
int thor_ibc_predict8(const thor_ibc_plane planes[3],
    int x, int y, int width, int height, int dx, int dy,
    uint8_t *dst[3], const ptrdiff_t dst_stride[3]);

/* Validation only: same rules as thor_ibc_predict8, writes nothing. */
int thor_ibc_check(const thor_ibc_plane planes[3],
    int x, int y, int width, int height, int dx, int dy);

/* ------------------------------------------------------------------------- */
/* Shared frame context used by the real encoder and decoder.                 */

#define THOR_IBC_HASH_BUCKETS 4096
#define THOR_IBC_HASH_WAYS 4
#define THOR_IBC_RECENT 1024
#define THOR_IBC_MAX_CANDS 6

typedef struct {
  uint64_t copy_blocks;
  uint64_t nonzero_residual_blocks;
  uint64_t zero_residual_blocks;
  int max_abs_dx;
  int max_abs_dy;
} thor_ibc_stats;

typedef struct {
  int x, y, w, h;
  int mode;
  int dx, dy;
  int nonzero;
} thor_ibc_commit_rec;

typedef struct {
  int enabled;
  int width, height, sub;
  int pw[3], ph[3];
  ptrdiff_t avail_stride[3];
  uint8_t *avail[3];              /* per-sample committed maps (final) */
  int32_t *hash_x, *hash_y;       /* THOR_IBC_HASH_BUCKETS * WAYS */
  uint32_t *hash_sig;
  uint8_t *hash_way;
  uint16_t *hash_cnt;
  int32_t *recent_x, *recent_y;   /* ring of committed block origins */
  uint32_t recent_head, recent_fill;
  int last_dx, last_dy, has_last;
  thor_ibc_commit_rec *log;       /* committed blocks in this picture */
  int log_count, log_cap;
  thor_ibc_commit_rec *pending;   /* suspended branch of the log */
  int pending_count, pending_cap;
  thor_ibc_stats stats;
} thor_ibc_ctx;

int thor_ibc_ctx_init(thor_ibc_ctx *ctx, int width, int height, int sub);
void thor_ibc_ctx_free(thor_ibc_ctx *ctx);

/* Start a new picture: withdraw all copy availability and search hints. */
void thor_ibc_ctx_begin_frame(thor_ibc_ctx *ctx);
/* Finish a picture, folding committed copy blocks into the statistics. */
void thor_ibc_ctx_end_frame(thor_ibc_ctx *ctx);

/* Fill planes from current-frame sample pointers. */
void thor_ibc_ctx_planes(const thor_ibc_ctx *ctx,
    const uint8_t *samples[3], const ptrdiff_t stride[3],
    thor_ibc_plane planes[3]);

/*
 * Publish one committed block reconstruction.  x/y/w/h are luma coordinates.
 * samples/strides point at the pre-filter current-frame reconstruction.  The
 * region becomes usable as an intra-copy source for later blocks.  Statistics
 * count final selected copy blocks only.
 */
void thor_ibc_ctx_commit(thor_ibc_ctx *ctx,
    const uint8_t *samples[3], const ptrdiff_t stride[3],
    int x, int y, int w, int h,
    int mode, int dx, int dy, int residual_nonzero);

/* Branch rollback: mark() returns a log position, rollback withdraws to it. */
int thor_ibc_ctx_mark(const thor_ibc_ctx *ctx);
void thor_ibc_ctx_rollback(thor_ibc_ctx *ctx, int mark);

/* Split-branch suspension: keep the branch commits aside while a competing
   large block is tried, restore them if the branch is selected again. */
void thor_ibc_ctx_suspend(thor_ibc_ctx *ctx, int mark);
void thor_ibc_ctx_resume(thor_ibc_ctx *ctx, int mark);
void thor_ibc_ctx_discard_pending(thor_ibc_ctx *ctx);

/* Full-region committed test used by the encoder fast path and tests. */
int thor_ibc_ctx_committed(const thor_ibc_ctx *ctx, int x, int y, int w, int h);

/*
 * Bounded search: collect legal copy displacements for the block at (x,y) and
 * return up to max_out candidates ordered by a cheap luma SAD.  Only
 * already-committed regions are proposed.
 */
int thor_ibc_ctx_candidates(const thor_ibc_ctx *ctx,
    const uint8_t *rec_y, ptrdiff_t rec_stride,
    const uint8_t *org_y, ptrdiff_t org_stride,
    int x, int y, int w, int h,
    int dx_out[], int dy_out[], int max_out);

/* Write the THOR_IBC_STATS_V1 artifact.  Returns nonzero on failure. */
int thor_ibc_write_stats(const char *path, const thor_ibc_stats *stats,
                         int width, int height, int frames);

/* Read-only view of the selected blocks committed so far in this picture.
   Rolled-back branch commits are not included.  Intended for tests and
   diagnostics; ordinary coding never reads it. */
int thor_ibc_ctx_log_size(const thor_ibc_ctx *ctx);
const thor_ibc_commit_rec *thor_ibc_ctx_log_at(const thor_ibc_ctx *ctx, int i);
int thor_ibc_ctx_stats(const thor_ibc_ctx *ctx, thor_ibc_stats *out);

/*
 * Read-only observation point for tests.  Production is independent of it:
 * callers check for NULL first and never branch on its presence.  It is
 * invoked when a real block reconstruction is committed, before any loop
 * filter runs, with the pre-filter reconstruction and, for copy blocks, the
 * copy displacement.  ctx is the encoder_info_t or decoder_info_t pointer.
 */
typedef void (*thor_ibc_observer)(void *ctx, int x, int y, int w, int h,
    int mode, int dx, int dy, int residual_nonzero,
    const uint8_t *rec_y, int rec_stride, int is_decoder);
extern thor_ibc_observer thor_ibc_observe;

#endif

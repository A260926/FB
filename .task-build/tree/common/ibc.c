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

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "ibc.h"

/* Optional read-only observation point; production never sets it. */
thor_ibc_observer thor_ibc_observe = NULL;

static int ibc_is_even(int v) { return (v & 1) == 0; }
static int ibc_min(int a, int b) { return a < b ? a : b; }
static int ibc_max(int a, int b) { return a > b ? a : b; }

/* Rectangles are half-open.  Returns 1 when they share at least one sample. */
static int ibc_rects_overlap(int ax, int ay, int aw, int ah,
                             int bx, int by, int bw, int bh)
{
  return ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah;
}

static int ibc_plane_source_committed(const thor_ibc_plane *p, int sx, int sy,
                                      int w, int h)
{
  for (int i = 0; i < h; i++)
    for (int j = 0; j < w; j++)
      if (!p->available[(ptrdiff_t)(sy + i) * p->available_stride + (sx + j)])
        return 0;
  return 1;
}

int thor_ibc_check(const thor_ibc_plane planes[3],
    int x, int y, int width, int height, int dx, int dy)
{
  int luma_w, luma_h;
  int sx, sy;

  if (!planes)
    return 1;
  for (int c = 0; c < 3; c++)
    if (!planes[c].samples || !planes[c].available)
      return 1;

  luma_w = planes[0].width;
  luma_h = planes[0].height;

  /* Geometry must be positive, inside the frame and chroma-co-sited. */
  if (width <= 0 || height <= 0 || x < 0 || y < 0)
    return 1;
  if (!ibc_is_even(x) || !ibc_is_even(y) || !ibc_is_even(width) ||
      !ibc_is_even(height) || !ibc_is_even(dx) || !ibc_is_even(dy))
    return 1;
  if (luma_w <= 0 || luma_h <= 0 || !ibc_is_even(luma_w) ||
      !ibc_is_even(luma_h))
    return 1;
  if (x + width > luma_w || y + height > luma_h)
    return 1;
  if (planes[1].width != luma_w / 2 || planes[1].height != luma_h / 2 ||
      planes[2].width != luma_w / 2 || planes[2].height != luma_h / 2)
    return 1;

  sx = x + dx;
  sy = y + dy;

  /* Source rectangle must be completely inside the frame. */
  if (sx < 0 || sy < 0 || sx + width > luma_w || sy + height > luma_h)
    return 1;

  /* Source and destination must not share any sample (luma implies chroma). */
  if (ibc_rects_overlap(x, y, width, height, sx, sy, width, height))
    return 1;

  /* Whole source rectangle must be committed in every plane. */
  for (int c = 0; c < 3; c++) {
    int csx = c ? sx >> 1 : sx;
    int csy = c ? sy >> 1 : sy;
    int cw = c ? width >> 1 : width;
    int ch = c ? height >> 1 : height;
    if (!ibc_plane_source_committed(&planes[c], csx, csy, cw, ch)) {
      return 1;
    }
  }
  return 0;
}

int thor_ibc_predict8(const thor_ibc_plane planes[3],
    int x, int y, int width, int height, int dx, int dy,
    uint8_t *dst[3], const ptrdiff_t dst_stride[3])
{
  int sx, sy;

  if (!dst || !dst_stride)
    return 1;
  for (int c = 0; c < 3; c++)
    if (!dst[c])
      return 1;

  if (thor_ibc_check(planes, x, y, width, height, dx, dy))
    return 1;

  sx = x + dx;
  sy = y + dy;

  /* Legal: perform the copy for all three planes. */
  for (int c = 0; c < 3; c++) {
    int csx = c ? sx >> 1 : sx;
    int csy = c ? sy >> 1 : sy;
    int cw = c ? width >> 1 : width;
    int ch = c ? height >> 1 : height;
    for (int i = 0; i < ch; i++) {
      memcpy(dst[c] + (ptrdiff_t)i * dst_stride[c],
             planes[c].samples + (ptrdiff_t)(csy + i) * planes[c].stride + csx,
             (size_t)cw);
    }
  }
  return 0;
}

/* ------------------------------------------------------------------------- */
/* Frame context                                                              */

static uint32_t quad_sig(const uint8_t *s, ptrdiff_t stride)
{
  uint32_t sig = 0;
  for (int q = 0; q < 4; q++) {
    int ox = (q & 1) * 4;
    int oy = (q >> 1) * 4;
    unsigned sum = 0;
    for (int i = 0; i < 4; i++)
      for (int j = 0; j < 4; j++)
        sum += s[(ptrdiff_t)(oy + i) * stride + ox + j];
    sig = (sig << 5) | ((sum >> 4) >> 3); /* 4x4 mean, 5 coarse bits */
  }
  return sig;
}

static uint32_t sig_bucket(uint32_t sig)
{
  sig ^= sig >> 11;
  sig ^= sig >> 6;
  return sig & (THOR_IBC_HASH_BUCKETS - 1);
}

static void ctx_hash_insert(thor_ibc_ctx *ctx, const uint8_t *y,
                            ptrdiff_t stride, int x, int ypos)
{
  uint32_t sig;
  uint32_t b;
  int way, idx;
  if (x + 8 > ctx->width || ypos + 8 > ctx->height)
    return;
  sig = quad_sig(y + (ptrdiff_t)ypos * stride + x, stride);
  b = sig_bucket(sig);
  if (ctx->hash_cnt[b] < THOR_IBC_HASH_WAYS) {
    way = ctx->hash_cnt[b];
    ctx->hash_way[b] = (uint8_t)(ctx->hash_cnt[b] + 1);
  } else {
    way = ctx->hash_cnt[b] % THOR_IBC_HASH_WAYS;
  }
  ctx->hash_cnt[b]++;
  idx = b * THOR_IBC_HASH_WAYS + way;
  ctx->hash_x[idx] = x;
  ctx->hash_y[idx] = ypos;
  ctx->hash_sig[idx] = sig;
}

static void ctx_recent_push(thor_ibc_ctx *ctx, int x, int y)
{
  uint32_t i = ctx->recent_head % THOR_IBC_RECENT;
  ctx->recent_x[i] = x;
  ctx->recent_y[i] = y;
  ctx->recent_head++;
  if (ctx->recent_fill < THOR_IBC_RECENT)
    ctx->recent_fill++;
}

int thor_ibc_ctx_init(thor_ibc_ctx *ctx, int width, int height, int sub)
{
  memset(ctx, 0, sizeof(*ctx));
  ctx->width = width;
  ctx->height = height;
  ctx->sub = sub;
  ctx->pw[0] = width;            ctx->ph[0] = height;
  ctx->pw[1] = width >> sub;     ctx->ph[1] = height >> sub;
  ctx->pw[2] = width >> sub;     ctx->ph[2] = height >> sub;
  for (int c = 0; c < 3; c++) {
    ctx->avail_stride[c] = ctx->pw[c];
    ctx->avail[c] = calloc((size_t)ctx->pw[c] * ctx->ph[c], 1);
    if (!ctx->avail[c])
      goto fail;
  }
  ctx->hash_x = malloc(sizeof(int32_t) * THOR_IBC_HASH_BUCKETS * THOR_IBC_HASH_WAYS);
  ctx->hash_y = malloc(sizeof(int32_t) * THOR_IBC_HASH_BUCKETS * THOR_IBC_HASH_WAYS);
  ctx->hash_sig = malloc(sizeof(uint32_t) * THOR_IBC_HASH_BUCKETS * THOR_IBC_HASH_WAYS);
  ctx->hash_way = malloc(sizeof(uint8_t) * THOR_IBC_HASH_BUCKETS);
  ctx->hash_cnt = malloc(sizeof(uint16_t) * THOR_IBC_HASH_BUCKETS);
  ctx->recent_x = malloc(sizeof(int32_t) * THOR_IBC_RECENT);
  ctx->recent_y = malloc(sizeof(int32_t) * THOR_IBC_RECENT);
  if (!ctx->hash_x || !ctx->hash_y || !ctx->hash_sig || !ctx->hash_way ||
      !ctx->hash_cnt || !ctx->recent_x || !ctx->recent_y)
    goto fail;
  ctx->log_cap = 256;
  ctx->log = malloc(sizeof(thor_ibc_commit_rec) * ctx->log_cap);
  if (!ctx->log)
    goto fail;
  memset(ctx->hash_cnt, 0, sizeof(uint16_t) * THOR_IBC_HASH_BUCKETS);
  memset(ctx->hash_way, 0, sizeof(uint8_t) * THOR_IBC_HASH_BUCKETS);
  return 0;
fail:
  thor_ibc_ctx_free(ctx);
  return 1;
}

void thor_ibc_ctx_free(thor_ibc_ctx *ctx)
{
  if (!ctx) return;
  for (int c = 0; c < 3; c++) {
    free(ctx->avail[c]);
    ctx->avail[c] = NULL;
  }
  free(ctx->hash_x); ctx->hash_x = NULL;
  free(ctx->hash_y); ctx->hash_y = NULL;
  free(ctx->hash_sig); ctx->hash_sig = NULL;
  free(ctx->hash_way); ctx->hash_way = NULL;
  free(ctx->hash_cnt); ctx->hash_cnt = NULL;
  free(ctx->recent_x); ctx->recent_x = NULL;
  free(ctx->recent_y); ctx->recent_y = NULL;
  free(ctx->log); ctx->log = NULL;
  free(ctx->pending); ctx->pending = NULL;
  ctx->log_count = ctx->log_cap = 0;
  ctx->pending_count = ctx->pending_cap = 0;
}

static void ctx_fold_frame(thor_ibc_ctx *ctx)
{
  for (int i = 0; i < ctx->log_count; i++) {
    thor_ibc_commit_rec *r = &ctx->log[i];
    if (r->mode != THOR_IBC_OBS_IBC)
      continue;
    ctx->stats.copy_blocks++;
    if (r->nonzero)
      ctx->stats.nonzero_residual_blocks++;
    else
      ctx->stats.zero_residual_blocks++;
    if (abs(r->dx) > ctx->stats.max_abs_dx) ctx->stats.max_abs_dx = abs(r->dx);
    if (abs(r->dy) > ctx->stats.max_abs_dy) ctx->stats.max_abs_dy = abs(r->dy);
  }
  ctx->log_count = 0;
}

void thor_ibc_ctx_begin_frame(thor_ibc_ctx *ctx)
{
  if (!ctx) return;
  ctx_fold_frame(ctx);
  for (int c = 0; c < 3; c++)
    if (ctx->avail[c])
      memset(ctx->avail[c], 0, (size_t)ctx->pw[c] * ctx->ph[c]);
  if (ctx->hash_cnt)
    memset(ctx->hash_cnt, 0, sizeof(uint16_t) * THOR_IBC_HASH_BUCKETS);
  if (ctx->hash_way)
    memset(ctx->hash_way, 0, sizeof(uint8_t) * THOR_IBC_HASH_BUCKETS);
  ctx->recent_head = 0;
  ctx->recent_fill = 0;
  ctx->has_last = 0;
  ctx->last_dx = ctx->last_dy = 0;
  ctx->log_count = 0;
  ctx->pending_count = 0;
}

void thor_ibc_ctx_end_frame(thor_ibc_ctx *ctx)
{
  if (!ctx) return;
  ctx_fold_frame(ctx);
}

void thor_ibc_ctx_planes(const thor_ibc_ctx *ctx,
    const uint8_t *samples[3], const ptrdiff_t stride[3],
    thor_ibc_plane planes[3])
{
  for (int c = 0; c < 3; c++) {
    planes[c].samples = samples[c];
    planes[c].available = ctx->avail[c];
    planes[c].stride = stride[c];
    planes[c].available_stride = ctx->avail_stride[c];
    planes[c].width = ctx->pw[c];
    planes[c].height = ctx->ph[c];
  }
}

int thor_ibc_ctx_committed(const thor_ibc_ctx *ctx, int x, int y, int w, int h)
{
  if (!ctx || x < 0 || y < 0 || w <= 0 || h <= 0)
    return 0;
  if (x + w > ctx->width || y + h > ctx->height)
    return 0;
  for (int c = 0; c < 3; c++) {
    int cx = c ? x >> 1 : x;
    int cy = c ? y >> 1 : y;
    int cw = c ? w >> 1 : w;
    int ch = c ? h >> 1 : h;
    for (int i = 0; i < ch; i++)
      for (int j = 0; j < cw; j++)
        if (!ctx->avail[c][(ptrdiff_t)(cy + i) * ctx->avail_stride[c] + cx + j])
          return 0;
  }
  return 1;
}

static void ctx_clear_avail_rect(thor_ibc_ctx *ctx, int x, int y, int w, int h)
{
  for (int c = 0; c < 3; c++) {
    int cx = c ? x >> 1 : x;
    int cy = c ? y >> 1 : y;
    int cw = c ? w >> 1 : w;
    int ch = c ? h >> 1 : h;
    for (int i = 0; i < ch; i++)
      memset(ctx->avail[c] + (ptrdiff_t)(cy + i) * ctx->avail_stride[c] + cx,
             0, (size_t)cw);
  }
}

static void ctx_mark_avail_rect(thor_ibc_ctx *ctx, int x, int y, int w, int h)
{
  for (int c = 0; c < 3; c++) {
    int cx = c ? x >> 1 : x;
    int cy = c ? y >> 1 : y;
    int cw = c ? w >> 1 : w;
    int ch = c ? h >> 1 : h;
    for (int i = 0; i < ch; i++)
      memset(ctx->avail[c] + (ptrdiff_t)(cy + i) * ctx->avail_stride[c] + cx,
             1, (size_t)cw);
  }
}

static thor_ibc_commit_rec *ctx_log_append(thor_ibc_ctx *ctx)
{
  if (ctx->log_count >= ctx->log_cap) {
    int cap = ctx->log_cap ? ctx->log_cap * 2 : 256;
    thor_ibc_commit_rec *p = realloc(ctx->log, sizeof(thor_ibc_commit_rec) * cap);
    if (!p) return NULL;
    ctx->log = p;
    ctx->log_cap = cap;
  }
  return &ctx->log[ctx->log_count++];
}

void thor_ibc_ctx_commit(thor_ibc_ctx *ctx,
    const uint8_t *samples[3], const ptrdiff_t stride[3],
    int x, int y, int w, int h,
    int mode, int dx, int dy, int residual_nonzero)
{
  thor_ibc_commit_rec *r;
  if (!ctx || w <= 0 || h <= 0)
    return;
  r = ctx_log_append(ctx);
  if (!r)
    return;
  r->x = x; r->y = y; r->w = w; r->h = h;
  r->mode = mode;
  r->dx = dx; r->dy = dy;
  r->nonzero = residual_nonzero ? 1 : 0;
  ctx_mark_avail_rect(ctx, x, y, w, h);

  /* Search hints are only hints: legality is always revalidated. */
  for (int yy = y; yy + 8 <= y + h; yy += 8)
    for (int xx = x; xx + 8 <= x + w; xx += 8)
      ctx_hash_insert(ctx, samples[0], stride[0], xx, yy);
  ctx_recent_push(ctx, x, y);
  if (mode == THOR_IBC_OBS_IBC) {
    ctx->last_dx = dx;
    ctx->last_dy = dy;
    ctx->has_last = 1;
  }
}

int thor_ibc_ctx_mark(const thor_ibc_ctx *ctx)
{
  return ctx ? ctx->log_count : 0;
}

void thor_ibc_ctx_rollback(thor_ibc_ctx *ctx, int mark)
{
  if (!ctx) return;
  if (mark < 0) mark = 0;
  if (mark > ctx->log_count) mark = ctx->log_count;
  while (ctx->log_count > mark) {
    thor_ibc_commit_rec *r = &ctx->log[--ctx->log_count];
    ctx_clear_avail_rect(ctx, r->x, r->y, r->w, r->h);
  }
}

void thor_ibc_ctx_suspend(thor_ibc_ctx *ctx, int mark)
{
  int n;
  if (!ctx) return;
  if (mark < 0) mark = 0;
  if (mark > ctx->log_count) mark = ctx->log_count;
  n = ctx->log_count - mark;
  if (n <= 0) {
    ctx->pending_count = 0;
    return;
  }
  if (n > ctx->pending_cap) {
    int cap = ctx->pending_cap ? ctx->pending_cap : 256;
    thor_ibc_commit_rec *p;
    while (cap < n) cap *= 2;
    p = realloc(ctx->pending, sizeof(thor_ibc_commit_rec) * cap);
    if (!p) {
      thor_ibc_ctx_rollback(ctx, mark);
      ctx->pending_count = 0;
      return;
    }
    ctx->pending = p;
    ctx->pending_cap = cap;
  }
  memcpy(ctx->pending, ctx->log + mark, sizeof(thor_ibc_commit_rec) * n);
  ctx->pending_count = n;
  while (ctx->log_count > mark) {
    thor_ibc_commit_rec *r = &ctx->log[--ctx->log_count];
    ctx_clear_avail_rect(ctx, r->x, r->y, r->w, r->h);
  }
}

void thor_ibc_ctx_resume(thor_ibc_ctx *ctx, int mark)
{
  if (!ctx) return;
  (void)mark;
  for (int i = 0; i < ctx->pending_count; i++) {
    thor_ibc_commit_rec *src = &ctx->pending[i];
    thor_ibc_commit_rec *dst = ctx_log_append(ctx);
    if (!dst) break;
    *dst = *src;
    ctx_mark_avail_rect(ctx, src->x, src->y, src->w, src->h);
  }
  ctx->pending_count = 0;
}

void thor_ibc_ctx_discard_pending(thor_ibc_ctx *ctx)
{
  if (ctx) ctx->pending_count = 0;
}

static int ctx_legal_disp(const thor_ibc_ctx *ctx, int x, int y, int w, int h,
                          int dx, int dy)
{
  int sx, sy;
  if ((dx & 1) || (dy & 1))
    return 0;
  sx = x + dx;
  sy = y + dy;
  if (sx < 0 || sy < 0 || sx + w > ctx->width || sy + h > ctx->height)
    return 0;
  if (x < sx + w && sx < x + w && y < sy + h && sy < y + h)
    return 0;
  return thor_ibc_ctx_committed(ctx, sx, sy, w, h);
}

static unsigned cand_sad(const uint8_t *org, ptrdiff_t ostride,
                         const uint8_t *src, ptrdiff_t sstride,
                         int w, int h)
{
  unsigned sad = 0;
  for (int i = 0; i < h; i++)
    for (int j = 0; j < w; j++)
      sad += (unsigned)abs((int)org[(ptrdiff_t)i * ostride + j] -
                           (int)src[(ptrdiff_t)i * sstride + j]);
  return sad;
}

static void cand_add(int dxs[], int dys[], int sads[], int *n, int max,
                     int dx, int dy, unsigned sad)
{
  int i, worst;
  for (i = 0; i < *n; i++)
    if (dxs[i] == dx && dys[i] == dy) {
      if (sad < (unsigned)sads[i]) sads[i] = (int)sad;
      return;
    }
  if (*n < max) {
    dxs[*n] = dx; dys[*n] = dy; sads[*n] = (int)sad; (*n)++;
    return;
  }
  worst = 0;
  for (i = 1; i < *n; i++)
    if (sads[i] > sads[worst]) worst = i;
  if ((int)sad < sads[worst]) {
    dxs[worst] = dx; dys[worst] = dy; sads[worst] = (int)sad;
  }
}

int thor_ibc_ctx_candidates(const thor_ibc_ctx *ctx,
    const uint8_t *rec_y, ptrdiff_t rec_stride,
    const uint8_t *org_y, ptrdiff_t org_stride,
    int x, int y, int w, int h,
    int dx_out[], int dy_out[], int max_out)
{
  static const int strides[] = { 8, 16, 32, 48, 64, 96, 128, 192, 256 };
  const int nstrides = (int)(sizeof(strides) / sizeof(strides[0]));
  int dxs[64], dys[64], sads[64];
  int n = 0;

  if (!ctx || max_out <= 0 || w <= 0 || h <= 0 ||
      w > ctx->width || h > ctx->height)
    return 0;
  if (max_out > 64) max_out = 64;

  /* Content hash of the destination 8x8 cell. */
  if (x + 8 <= ctx->width && y + 8 <= ctx->height) {
    uint32_t sig = quad_sig(org_y + (ptrdiff_t)y * org_stride + x, org_stride);
    uint32_t b = sig_bucket(sig);
    int valid = ctx->hash_way[b];
    for (int way = 0; way < valid; way++) {
      int idx = b * THOR_IBC_HASH_WAYS + way;
      int hx = ctx->hash_x[idx], hy = ctx->hash_y[idx];
      int dx, dy;
      unsigned sad;
      if (ctx->hash_sig[idx] != sig)
        continue;
      dx = hx - x; dy = hy - y;
      if (!ctx_legal_disp(ctx, x, y, w, h, dx, dy))
        continue;
      sad = cand_sad(org_y + (ptrdiff_t)y * org_stride + x, org_stride,
                     rec_y + (ptrdiff_t)(y + dy) * rec_stride + (x + dx),
                     rec_stride, w, h);
      cand_add(dxs, dys, sads, &n, max_out, dx, dy, sad);
    }
  }

  /* Recently reconstructed block origins (copy chains, local repeats). */
  {
    int look = ibc_min((int)ctx->recent_fill, 24);
    for (int i = 0; i < look; i++) {
      int idx = (int)((ctx->recent_head - 1 - i) % THOR_IBC_RECENT);
      int hx, hy, dx, dy;
      unsigned sad;
      if (idx < 0) idx += THOR_IBC_RECENT;
      hx = ctx->recent_x[idx];
      hy = ctx->recent_y[idx];
      dx = hx - x; dy = hy - y;
      if (!ctx_legal_disp(ctx, x, y, w, h, dx, dy))
        continue;
      sad = cand_sad(org_y + (ptrdiff_t)y * org_stride + x, org_stride,
                     rec_y + (ptrdiff_t)(y + dy) * rec_stride + (x + dx),
                     rec_stride, w, h);
      cand_add(dxs, dys, sads, &n, max_out, dx, dy, sad);
    }
  }

  /* Last copy vector of the frame. */
  if (ctx->has_last) {
    int dx = ctx->last_dx, dy = ctx->last_dy;
    if (ctx_legal_disp(ctx, x, y, w, h, dx, dy)) {
      unsigned sad = cand_sad(org_y + (ptrdiff_t)y * org_stride + x, org_stride,
                              rec_y + (ptrdiff_t)(y + dy) * rec_stride + (x + dx),
                              rec_stride, w, h);
      cand_add(dxs, dys, sads, &n, max_out, dx, dy, sad);
    }
  }

  /* Bounded fixed-distance set (regular panes and tiles). */
  for (int s = 0; s < nstrides; s++) {
    int d = strides[s];
    const int dirs[8][2] = {
      {-d, 0}, {d, 0}, {0, -d}, {0, d},
      {-d, -d}, {d, -d}, {-d, d}, {d, d}
    };
    for (int k = 0; k < 8; k++) {
      int dx = dirs[k][0], dy = dirs[k][1];
      unsigned sad;
      if (!ctx_legal_disp(ctx, x, y, w, h, dx, dy))
        continue;
      sad = cand_sad(org_y + (ptrdiff_t)y * org_stride + x, org_stride,
                     rec_y + (ptrdiff_t)(y + dy) * rec_stride + (x + dx),
                     rec_stride, w, h);
      cand_add(dxs, dys, sads, &n, max_out, dx, dy, sad);
    }
  }

  /* Sort ascending by SAD (small insertion sort). */
  for (int i = 1; i < n; i++) {
    int kdx = dxs[i], kdy = dys[i], ks = sads[i], j = i - 1;
    while (j >= 0 && sads[j] > ks) {
      dxs[j + 1] = dxs[j]; dys[j + 1] = dys[j]; sads[j + 1] = sads[j];
      j--;
    }
    dxs[j + 1] = kdx; dys[j + 1] = kdy; sads[j + 1] = ks;
  }
  for (int i = 0; i < n; i++) {
    dx_out[i] = dxs[i];
    dy_out[i] = dys[i];
  }
  return n;
}

int thor_ibc_write_stats(const char *path, const thor_ibc_stats *stats,
                         int width, int height, int frames)
{
  FILE *f;
  if (!path) return 0;
  f = fopen(path, "wb");
  if (!f) return 1;
  fprintf(f, "THOR_IBC_STATS_V1 %d %d %d %llu %llu %llu %d %d\n",
          width, height, frames,
          (unsigned long long)stats->copy_blocks,
          (unsigned long long)stats->nonzero_residual_blocks,
          (unsigned long long)stats->zero_residual_blocks,
          stats->max_abs_dx, stats->max_abs_dy);
  return fclose(f) != 0;
}

int thor_ibc_ctx_log_size(const thor_ibc_ctx *ctx)
{
  return ctx ? ctx->log_count : 0;
}

const thor_ibc_commit_rec *thor_ibc_ctx_log_at(const thor_ibc_ctx *ctx, int i)
{
  if (!ctx || i < 0 || i >= ctx->log_count)
    return NULL;
  return &ctx->log[i];
}

int thor_ibc_ctx_stats(const thor_ibc_ctx *ctx, thor_ibc_stats *out)
{
  if (!ctx || !out)
    return 1;
  *out = ctx->stats;
  return 0;
}

/*
** Copyright (c) 2017 rxi
**
** Permission is hereby granted, free of charge, to any person obtaining a copy
** of this software and associated documentation files (the "Software"), to
** deal in the Software without restriction, including without limitation the
** rights to use, copy, modify, merge, publish, distribute, sublicense, and/or
** sell copies of the Software, and to permit persons to whom the Software is
** furnished to do so, subject to the following conditions:
**
** The above copyright notice and this permission notice shall be included in
** all copies or substantial portions of the Software.
**
** THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
** IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
** FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
** AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
** LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
** FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
** IN THE SOFTWARE.
*/

/*
** Retimed sources.
**
** The source audio is treated as a continuous piecewise-linear signal x(s)
** over source frame coordinates: integer positions hold the source PCM, the
** signal is linearly interpolated between neighbouring frames, and x(L) = 0
** closes the signal at the source length.  The caller supplies a
** piecewise-linear map T(s) from source coordinates to output coordinates,
** given by knots with strictly increasing source_frame.  Each output frame j
** owns the half-open output cell [j, j+1); its value is the signed area of
** x(s) integrated over every source interval whose image T(s) lies in that
** cell, i.e. the integral uses the source frame coordinate and is *not*
** normalised by the local slope.  A fold (negative slope) therefore
** contributes positively, a two-fold compression of a constant signal
** doubles its amplitude, and a map that stays on one output frame deposits
** the whole integral there at once (no division by zero).  Areas falling
** outside [0, output_frames) are discarded rather than pushed to an edge.
**
** The baker integrates the waveform exactly (trapezoids over each linear
** section, with closed form for sections cut at non-integer intersections)
** while streaming the source through its ordinary event handler in chunks of
** at most 256 frames.  Only O(output_frames + knot_count) memory is used;
** the input is never stored whole and no per-cell scan of the source is
** performed.  Every check and allocation happens before the first read, so a
** failed construction neither emits source events nor claims udata.
*/

#include <stdlib.h>
#include <string.h>

#include "cmixer.h"
#include "cm_internal.h"

#define RETIME_CHUNK      (256)
#define RETIME_MAX_FRAMES (1000000)
#define RETIME_MAX_KNOTS  (4096)

typedef struct {
  double s;
  double t;
} KnotD;

/* Sequential source reader: frames are requested from the handler in chunks
** of RETIME_CHUNK frames, always forward, and the reader only ever needs the
** frame currently being integrated plus a single lookahead frame.  The last
** frame of a chunk is cached across a refill so that a linear section
** straddling the chunk boundary can still be interpolated exactly. */
typedef struct {
  cm_Int16 buf[RETIME_CHUNK * 2];
  int chunk;        /* Index of the chunk currently held, or -1 */
  int base;         /* Absolute frame index of buf[0] */
  int have;         /* Frames held in buf */
  int length;       /* Source length L */
  int cache_index;  /* Absolute index held in cache, or -1 */
  double cache_l;
  double cache_r;
  int read;         /* Total frames pulled from the handler */
} Reader;

typedef struct {
  cm_Stereo64 *baked;   /* Wide per-output-frame accumulation */
  int output_frames;
} Baker;


static const char * retime_error(const char *msg) {
  return cm_set_error(msg);
}


/*============================================================================
** Source reading
**============================================================================*/

static int read_chunk(Reader *r, int chunk, const cm_SourceInfo *info) {
  int start = chunk * RETIME_CHUNK;
  int frames = info->length - start;
  cm_Event e;

  if (frames <= 0) {
    return 0;
  }
  if (frames > RETIME_CHUNK) {
    frames = RETIME_CHUNK;
  }
  e.type = CM_EVENT_SAMPLES;
  e.udata = info->udata;
  e.buffer = r->buf;
  e.length = frames * 2;
  e.msg = NULL;
  info->handler(&e);

  r->chunk = chunk;
  r->base = start;
  r->have = frames;
  r->read += frames;
  return 1;
}


/* Fetch frame `n` (monotonically non-decreasing across calls) into the
** reader. */
static void fetch_frame(Reader *r, int n, const cm_SourceInfo *info) {
  int chunk = n / RETIME_CHUNK;
  int last;

  if (r->chunk == chunk) {
    return;
  }
  if (r->chunk >= 0 && chunk == r->chunk + 1) {
    /* Remember the last frame of the outgoing chunk: the section straddling
    ** the boundary still needs it after the next chunk is loaded. */
    last = chunk * RETIME_CHUNK - 1;
    if (last >= r->base && last < r->base + r->have) {
      r->cache_index = last;
      r->cache_l = r->buf[(last - r->base) * 2];
      r->cache_r = r->buf[(last - r->base) * 2 + 1];
    }
  }
  read_chunk(r, chunk, info);
}


static double frame_sample(Reader *r, int n, int channel, const cm_SourceInfo *info) {
  int off;

  if (n < 0 || n >= r->length) {
    return 0.;
  }
  if (n == r->cache_index) {
    return channel ? r->cache_r : r->cache_l;
  }
  fetch_frame(r, n, info);
  off = (n - r->base) * 2 + channel;
  return r->buf[off];
}


/* Value of the continuous signal x(s) at source coordinate `s`. */
static void sample_at(Reader *r, const cm_SourceInfo *info, double s,
                      double *l, double *rr) {
  int n;
  double p, a0, a1, b0, b1;

  if (s < 0.) {
    s = 0.;
  }
  if (s >= r->length) {
    *l = 0.;
    *rr = 0.;
    return;
  }
  n = (int) s;
  p = s - n;
  a0 = frame_sample(r, n, 0, info);
  a1 = frame_sample(r, n + 1, 0, info);
  b0 = frame_sample(r, n, 1, info);
  b1 = frame_sample(r, n + 1, 1, info);
  *l = a0 + (a1 - a0) * p;
  *rr = b0 + (b1 - b0) * p;
}


/* Exact integral of x(s) from source coordinate u to v (0 <= u <= v <= L),
** evaluated as trapezoids over every linear section.  The reader is only
** advanced forwards. */
static void integrate_span(Reader *r, const cm_SourceInfo *info,
                           double u, double v, double *il, double *ir) {
  double outl = 0., outr = 0.;

  if (u < 0.) u = 0.;
  if (v > r->length) v = (double) r->length;
  while (u < v) {
    double end, x0l, x0r, x1l, x1r;
    int n = (int) u;
    if (n >= r->length) {
      break;
    }
    end = v < (double) (n + 1) ? v : (double) (n + 1);
    sample_at(r, info, u, &x0l, &x0r);
    sample_at(r, info, end, &x1l, &x1r);
    outl += (x0l + x1l) * (end - u) * 0.5;
    outr += (x0r + x1r) * (end - u) * 0.5;
    u = end;
  }
  *il = outl;
  *ir = outr;
}


/*============================================================================
** Baking
**============================================================================*/

static void deposit(Baker *b, int cell, double l, double r) {
  if (cell >= 0 && cell < b->output_frames) {
    b->baked[cell].l += l;
    b->baked[cell].r += r;
  }
}


static void bake_segment(Baker *b, Reader *r, const cm_SourceInfo *info,
                         int s0, int s1, int t0, int t1) {
  double slope, sa, sb, lo, hi, il, ir;

  if (t0 == t1) {
    /* Constant map: the entire source interval lands on one cell. */
    integrate_span(r, info, (double) s0, (double) s1, &il, &ir);
    deposit(b, t0, il, ir);
    return;
  }

  slope = (double) (t1 - t0) / (double) (s1 - s0);
  if (t1 > t0) {
    int j;
    for (j = t0; j < t1; j++) {
      sa = (double) s0 + (double) (j - t0) / slope;
      sb = (double) s0 + (double) (j + 1 - t0) / slope;
      lo = sa < (double) s0 ? (double) s0 : sa;
      hi = sb > (double) s1 ? (double) s1 : sb;
      integrate_span(r, info, lo, hi, &il, &ir);
      deposit(b, j, il, ir);
    }
  } else {
    /* Negative slope: as s grows the output coordinate falls, so the cells
    ** are visited from t0-1 down to t1 to keep the source reader forward. */
    int j;
    for (j = t0 - 1; j >= t1; j--) {
      sa = (double) s0 + (double) (j + 1 - t0) / slope;
      sb = (double) s0 + (double) (j - t0) / slope;
      lo = sa < sb ? sa : sb;
      hi = sa < sb ? sb : sa;
      if (lo < (double) s0) lo = (double) s0;
      if (hi > (double) s1) hi = (double) s1;
      integrate_span(r, info, lo, hi, &il, &ir);
      deposit(b, j, il, ir);
    }
  }
}


/*============================================================================
** Public constructor
**============================================================================*/

cm_Source* cm_new_retimed_source(const cm_SourceInfo *info,
                                 const cm_RetimeKnot *knots,
                                 int knot_count, int output_frames) {
  cm_Source *src;
  Baker b;
  Reader r;
  KnotD *map = NULL;
  cm_Event e;
  int i, L;

  /* ---- Validation ------------------------------------------------------ */

  if (!info || !info->handler) {
    retime_error("invalid source info");
    return NULL;
  }
  L = info->length;
  if (L < 1 || L > RETIME_MAX_FRAMES) {
    retime_error("invalid source length");
    return NULL;
  }
  if (info->samplerate != cm_master_samplerate()) {
    retime_error("retimed source samplerate must match the master rate");
    return NULL;
  }
  if (output_frames < 1 || output_frames > RETIME_MAX_FRAMES) {
    retime_error("invalid output length");
    return NULL;
  }
  if (!knots || knot_count < 2 || knot_count > RETIME_MAX_KNOTS) {
    retime_error("invalid knot count");
    return NULL;
  }
  for (i = 0; i < knot_count; i++) {
    if (knots[i].output_frame < -RETIME_MAX_FRAMES ||
        knots[i].output_frame > RETIME_MAX_FRAMES) {
      retime_error("knot output frame out of range");
      return NULL;
    }
    if (knots[i].source_frame < 0 || knots[i].source_frame > L) {
      retime_error("knot source frame out of range");
      return NULL;
    }
    if (i > 0 && knots[i].source_frame <= knots[i - 1].source_frame) {
      retime_error("knot source frames must strictly increase");
      return NULL;
    }
  }
  if (knots[0].source_frame != 0 || knots[knot_count - 1].source_frame != L) {
    retime_error("knots must span the source from 0 to L");
    return NULL;
  }

  /* ---- Memory preparation, before any source event -------------------- */

  src = cm_source_alloc();
  if (!src) {
    return NULL;
  }
  b.baked = calloc((size_t) output_frames, sizeof(*b.baked));
  if (!b.baked) {
    free(src);
    retime_error("allocation failed");
    return NULL;
  }
  b.output_frames = output_frames;
  map = malloc((size_t) knot_count * sizeof(*map));
  if (!map) {
    free(b.baked);
    free(src);
    retime_error("allocation failed");
    return NULL;
  }
  for (i = 0; i < knot_count; i++) {
    map[i].s = knots[i].source_frame;
    map[i].t = knots[i].output_frame;
  }

  /* ---- Bake, consuming the source exactly once ------------------------ */

  memset(&r, 0, sizeof(r));
  r.chunk = -1;
  r.cache_index = -1;
  r.length = L;

  e.type = CM_EVENT_REWIND;
  e.udata = info->udata;
  e.buffer = NULL;
  e.length = 0;
  e.msg = NULL;
  info->handler(&e);

  for (i = 0; i + 1 < knot_count; i++) {
    bake_segment(&b, &r, info,
                 (int) map[i].s, (int) map[i + 1].s,
                 (int) map[i].t, (int) map[i + 1].t);
  }
  free(map);

  /* ---- Build the source ----------------------------------------------- */

  src->handler = info->handler;
  src->udata = info->udata;
  src->samplerate = info->samplerate;
  src->length = output_frames;   /* Length and position are in output frames */
  src->baked = b.baked;
  src->baked_frames = output_frames;
  src->rate = CM_FX_UNIT;
  src->loop = 0;
  src->rewind = 0;
  src->state = CM_STATE_STOPPED;
  src->position = 0;
  src->active = 0;
  cm_set_gain(src, 1);
  cm_set_pan(src, 0);
  return src;
}

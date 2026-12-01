/*
** Contract tests for cm_new_retimed_source().
**
** The reference implementation below is deliberately independent of
** src/cm_retime.c: it partitions each map segment at every integer output
** boundary it crosses, sorts the breakpoints in source order, decides which
** output cell each resulting sub-interval belongs to by sampling its midpoint,
** and then integrates the piecewise-linear source signal with plain
** trapezoids.  Results are compared at the final int16 stage (a one-unit
** rounding difference is allowed).
*/

#include "task_support/check.h"
#include "cmixer.h"

#include <stdlib.h>
#include <string.h>
#include <math.h>

/* -------------------------------------------------------------------------*/
/* Source signal and handler                                                */
/* -------------------------------------------------------------------------*/

typedef struct {
  int pos;
  int reads;
  int destroys;
  int rewinds;
  int chunk_max;
  int bad_events;   /* events emitted in an unexpected order */
} State;

static int sig_l(int n) {
  return ((n * 37) % 401) - 200;
}

static int sig_r(int n) {
  return -(((n * 53) % 301) - 150);
}

static void feed(cm_Event *e) {
  State *s = e->udata;
  int i;
  switch (e->type) {
    case CM_EVENT_REWIND:
      s->pos = 0;
      s->rewinds++;
      break;
    case CM_EVENT_DESTROY:
      s->destroys++;
      break;
    case CM_EVENT_SAMPLES:
      if (e->length <= 0 || (e->length & 1) || e->length / 2 > 256) {
        s->bad_events++;
      }
      if (e->length / 2 > s->chunk_max) {
        s->chunk_max = e->length / 2;
      }
      s->reads += e->length / 2;
      for (i = 0; i < e->length / 2; i++) {
        e->buffer[2 * i] = (cm_Int16) sig_l(s->pos);
        e->buffer[2 * i + 1] = (cm_Int16) sig_r(s->pos);
        s->pos++;
      }
      break;
    default:
      break;
  }
}

/* -------------------------------------------------------------------------*/
/* Independent reference                                                     */
/* -------------------------------------------------------------------------*/

/* Continuous source signal, linear between integer frames, zero from L on. */
static double x_at(double s, int L, int channel) {
  int n = (int) s;
  double p;
  double a, b;
  if (s <= 0.) return (channel ? sig_r(0) : sig_l(0));
  if (s >= (double) L) return 0.;
  p = s - (double) n;
  if (channel) {
    a = sig_r(n);
    b = (n + 1 >= L) ? 0. : sig_r(n + 1);
  } else {
    a = sig_l(n);
    b = (n + 1 >= L) ? 0. : sig_l(n + 1);
  }
  return a + (b - a) * p;
}

/* Integral from u to v with a plain trapezoid walk over unit sections. */
static double ref_span(double u, double v, int L, int channel) {
  double total = 0.;
  if (u < 0.) u = 0.;
  if (v > (double) L) v = (double) L;
  if (v <= u) return 0.;
  while (u < v) {
    double n = (double) ((int) u);
    double end = v < n + 1. ? v : n + 1.;
    total += (x_at(u, L, channel) + x_at(end, L, channel)) * (end - u) * 0.5;
    u = end;
  }
  return total;
}

static double map_at(const cm_RetimeKnot *k, int nk, double s) {
  int i;
  for (i = 0; i + 1 < nk; i++) {
    if (s <= (double) k[i + 1].source_frame) {
      double span = (double) (k[i + 1].source_frame - k[i].source_frame);
      double p = (s - (double) k[i].source_frame) / span;
      return (double) k[i].output_frame +
             (double) (k[i + 1].output_frame - k[i].output_frame) * p;
    }
  }
  return (double) k[nk - 1].output_frame;
}

static int dbl_cmp(const void *a, const void *b) {
  double x = *(const double *) a, y = *(const double *) b;
  return x < y ? -1 : x > y ? 1 : 0;
}

/* Reference value of output cell j for one channel. */
static double ref_cell(int j, const cm_RetimeKnot *k, int nk, int L, int ch) {
  double total = 0.;
  int m;
  for (m = 0; m + 1 < nk; m++) {
    int s0 = k[m].source_frame, s1 = k[m + 1].source_frame;
    int t0 = k[m].output_frame, t1 = k[m + 1].output_frame;
    double slope, lo, hi, q, p;
    double *pts;
    int np = 0, cap, i;

    if (t0 == t1) {
      if (t0 == j) {
        total += ref_span((double) s0, (double) s1, L, ch);
      }
      continue;
    }
    cap = abs(t1 - t0) + 3;
    pts = malloc((size_t) cap * sizeof(*pts));
    if (!pts) return 0.;
    pts[np++] = (double) s0;
    pts[np++] = (double) s1;
    slope = (double) (t1 - t0) / (double) (s1 - s0);
    lo = t0 < t1 ? (double) t0 : (double) t1;
    hi = t0 < t1 ? (double) t1 : (double) t0;
    for (q = lo + 1.; q < hi; q += 1.) {
      p = (double) s0 + (q - (double) t0) / slope;
      if (p > (double) s0 && p < (double) s1) {
        pts[np++] = p;
      }
    }
    qsort(pts, (size_t) np, sizeof(*pts), dbl_cmp);
    for (i = 0; i + 1 < np; i++) {
      double a = pts[i], b = pts[i + 1];
      double mid, tm;
      if (b <= a) continue;
      mid = (a + b) * 0.5;
      tm = map_at(k, nk, mid);
      if (tm >= (double) j && tm < (double) (j + 1)) {
        total += ref_span(a, b, L, ch);
      }
    }
    free(pts);
  }
  return total;
}

static int round_q(double v) {
  return (int) (v < 0. ? v - 0.5 : v + 0.5);
}

/* -------------------------------------------------------------------------*/
/* Helpers                                                                   */
/* -------------------------------------------------------------------------*/

typedef struct {
  const cm_RetimeKnot *knots;
  int nk;
  int L;
  int frames;
  double *left;
  double *right;
} Ref;

static int ref_build(Ref *ref, const cm_RetimeKnot *knots, int nk, int L,
                     int frames) {
  int j;
  ref->knots = knots;
  ref->nk = nk;
  ref->L = L;
  ref->frames = frames;
  ref->left = calloc((size_t) frames, sizeof(double));
  ref->right = calloc((size_t) frames, sizeof(double));
  if (!ref->left || !ref->right) return 0;
  for (j = 0; j < frames; j++) {
    ref->left[j] = ref_cell(j, knots, nk, L, 0);
    ref->right[j] = ref_cell(j, knots, nk, L, 1);
  }
  ref->frames = frames;
  return 1;
}

static void ref_free(Ref *ref) {
  free(ref->left);
  free(ref->right);
}

static int compare(const cm_Int16 *out, const Ref *ref, int frames) {
  int j;
  for (j = 0; j < frames; j++) {
    int el = round_q(ref->left[j]);
    int er = round_q(ref->right[j]);
    int dl = out[2 * j] - el;
    int dr = out[2 * j + 1] - er;
    TASK_CHECK(dl >= -1 && dl <= 1);
    TASK_CHECK(dr >= -1 && dr <= 1);
  }
  return 0;
}

/* Construct a retimed source, render it in one go and compare to the
** reference. */
static int render_and_compare(const cm_RetimeKnot *knots, int nk, int L,
                              int frames, State *st) {
  cm_Source *src;
  cm_SourceInfo info;
  cm_Int16 *out;
  Ref ref;
  int ok;

  info.handler = feed;
  info.udata = st;
  info.samplerate = 48000;
  info.length = L;

  if (!ref_build(&ref, knots, nk, L, frames)) return 1;
  src = cm_new_retimed_source(&info, knots, nk, frames);
  if (!src) {
    ref_free(&ref);
    return 1;
  }
  out = calloc((size_t) frames * 2, sizeof(*out));
  if (!out) {
    cm_destroy_source(src);
    ref_free(&ref);
    return 1;
  }
  cm_play(src);
  cm_process(out, frames * 2);
  ok = compare(out, &ref, frames);
  free(out);
  ref_free(&ref);
  cm_destroy_source(src);
  return ok;
}

/* -------------------------------------------------------------------------*/
/* integral group                                                            */
/* -------------------------------------------------------------------------*/

static int case_identity(void) {
  static const cm_RetimeKnot k[] = {{0, 0}, {16, 16}};
  State st = {0};
  cm_init(48000);
  TASK_CHECK(render_and_compare(k, 2, 16, 16, &st) == 0);
  TASK_CHECK(st.reads == 16);
  TASK_CHECK(st.rewinds == 1);
  TASK_CHECK(st.bad_events == 0);
  return 0;
}

static int case_two_x_compression(void) {
  /* A two-times faster map halves the source span per output cell; the
  ** area of a constant signal grows accordingly. */
  static const cm_RetimeKnot k[] = {{0, 0}, {8, 4}};
  State st = {0};
  TASK_CHECK(render_and_compare(k, 2, 8, 4, &st) == 0);
  return 0;
}

static int case_fractional_intersections(void) {
  /* Non-integer crossings of every cell boundary. */
  static const cm_RetimeKnot k[] = {{0, 0}, {10, 4}, {20, 7}};
  State st = {0};
  TASK_CHECK(render_and_compare(k, 3, 20, 8, &st) == 0);
  return 0;
}

static int case_forward_and_back(void) {
  /* Forward fold then a negative-slope fold. */
  static const cm_RetimeKnot k[] = {{0, 0}, {4, 3}, {8, 0}, {12, 2}};
  State st = {0};
  TASK_CHECK(render_and_compare(k, 4, 12, 4, &st) == 0);
  return 0;
}

static int case_dwell_segment(void) {
  /* The middle segment keeps T at an integer output frame for its whole
  ** source span: its entire signed area must land in that one cell. */
  static const cm_RetimeKnot k[] = {{0, 0}, {3, 2}, {7, 2}, {10, 4}};
  State st = {0};
  TASK_CHECK(render_and_compare(k, 4, 10, 5, &st) == 0);
  return 0;
}

static int case_negative_output(void) {
  /* The early part of the map lies below zero.  Those areas are discarded;
  ** only the part that rises into cells 0..1 is kept. */
  static const cm_RetimeKnot k[] = {{0, -40}, {20, -4}, {30, 2}};
  State st = {0};
  cm_Source *src;
  cm_SourceInfo info;
  cm_Int16 out[8];
  Ref ref;
  int j;

  cm_init(48000);
  if (!ref_build(&ref, k, 3, 30, 2)) return 1;
  info.handler = feed;
  info.udata = &st;
  info.samplerate = 48000;
  info.length = 30;
  src = cm_new_retimed_source(&info, k, 3, 2);
  if (!src) { ref_free(&ref); return 1; }
  cm_play(src);
  cm_process(out, 4);
  TASK_CHECK(compare(out, &ref, 2) == 0);
  /* Some of the mapped area rose above zero, so cells 0 and 1 are non
  ** silent (the source waveform is non-zero throughout). */
  for (j = 0; j < 2; j++) {
    TASK_CHECK(out[2 * j] != 0 || out[2 * j + 1] != 0);
  }
  cm_destroy_source(src);
  ref_free(&ref);
  return 0;
}

static int case_upper_clip(void) {
  /* Areas above output_frames are discarded. */
  static const cm_RetimeKnot k[] = {{0, 0}, {5, 5}, {10, 10}};
  State st = {0};
  TASK_CHECK(render_and_compare(k, 3, 10, 4, &st) == 0);
  return 0;
}

static int case_lr_different(void) {
  /* Explicitly assert that the two channels are handled independently. */
  static const cm_RetimeKnot k[] = {{0, 0}, {3, 1}, {6, 2}};
  State st = {0};
  cm_Source *src;
  cm_SourceInfo info;
  cm_Int16 out[6];
  int i;

  cm_init(48000);
  info.handler = feed;
  info.udata = &st;
  info.samplerate = 48000;
  info.length = 6;
  src = cm_new_retimed_source(&info, k, 3, 3);
  TASK_CHECK(src != NULL);
  cm_play(src);
  cm_process(out, 6);
  /* Cell 0 receives the source span [0,3] for each channel independently. */
  {
    int le = round_q(ref_cell(0, k, 3, 6, 0));
    int re = round_q(ref_cell(0, k, 3, 6, 1));
    TASK_CHECK(abs(out[0] - le) <= 1);
    TASK_CHECK(abs(out[1] - re) <= 1);
    TASK_CHECK(out[0] != out[1]);
  }
  cm_destroy_source(src);
  return 0;
}

static int case_ring_boundary_128(void) {
  /* The baker requests 256-frame chunks and caches the last frame of a
  ** chunk.  Drive a mapping whose segment boundaries cross 128 and 256. */
  static const cm_RetimeKnot k[] = {
    {0, 0}, {130, 60}, {255, 120}, {400, 90}, {700, 300}
  };
  State st = {0};
  TASK_CHECK(render_and_compare(k, 5, 700, 300, &st) == 0);
  return 0;
}

/* -------------------------------------------------------------------------*/
/* mix group                                                                 */
/* -------------------------------------------------------------------------*/

typedef struct {
  int pos;
  int amplitude;
  int reads;
  int destroys;
} ConstState;

static void const_feed(cm_Event *e) {
  ConstState *s = e->udata;
  int i;
  switch (e->type) {
    case CM_EVENT_REWIND: s->pos = 0; break;
    case CM_EVENT_DESTROY: s->destroys++; break;
    case CM_EVENT_SAMPLES:
      s->reads += e->length / 2;
      for (i = 0; i < e->length / 2; i++) {
        e->buffer[2 * i] = (cm_Int16) s->amplitude;
        e->buffer[2 * i + 1] = (cm_Int16) s->amplitude;
        s->pos++;
      }
      break;
    default: break;
  }
}

/* Construct a retimed source of constant amplitude `amp` and length L. */
static cm_Source* make_const(int amp, int L,
                             const cm_RetimeKnot *k, int nk, int frames,
                             double gain, double pan, ConstState *st) {
  cm_SourceInfo info;
  cm_Source *src;
  info.handler = const_feed;
  info.udata = st;
  info.samplerate = 48000;
  info.length = L;
  st->amplitude = amp;
  src = cm_new_retimed_source(&info, k, nk, frames);
  if (!src) return NULL;
  cm_set_gain(src, gain);
  cm_set_pan(src, pan);
  return src;
}

static int case_wide_before_round(void) {
  /* 30000 is a valid int16 sample; the two-times fold makes each cell's
  ** raw area 60000, larger than int16.  A gain of 0.25 applied after the
  ** rebake must give 15000.  If the baked area had been clipped to int16
  ** first the result would be ~8191. */
  static const cm_RetimeKnot k[] = {{0, 0}, {16, 8}};
  ConstState a = {0, 0, 0, 0};
  cm_Source *s;
  cm_Int16 out[16];
  cm_init(48000);
  cm_set_master_gain(1.);
  s = make_const(30000, 16, k, 2, 8, 0.25, 0., &a);
  TASK_CHECK(s != NULL);
  cm_play(s);
  cm_process(out, 16);
  TASK_CHECK(out[0] == 15000);
  TASK_CHECK(out[2] == 15000);
  cm_destroy_source(s);
  return 0;
}

static int case_mix_two_sources(void) {
  /* Two retimed sources with opposing large areas plus an ordinary small
  ** source.  The two folded branches cancel from wide values (60000 and
  ** 58000, both beyond int16); if either branch were clipped first the
  ** residual would be lost.  The ordinary 2000 must survive. */
  static const cm_RetimeKnot k[] = {{0, 0}, {4, 1}, {8, 2}};
  ConstState a = {0, 0, 0, 0}, b = {0, 0, 0, 0}, o = {0, 0, 0, 0};
  cm_Source *sa, *sb, *so;
  cm_SourceInfo oi;
  cm_Int16 out[4];

  cm_init(48000);
  cm_set_master_gain(1.);
  sa = make_const(30000, 8, k, 3, 2, 1., 0., &a);
  sb = make_const(-29000, 8, k, 3, 2, 1., 0., &b);
  TASK_CHECK(sa != NULL && sb != NULL);
  /* Ordinary source, constant 2000. */
  oi.handler = const_feed;
  oi.udata = &o;
  oi.samplerate = 48000;
  oi.length = 1000;
  o.amplitude = 2000;
  so = cm_new_source(&oi);
  TASK_CHECK(so != NULL);
  cm_play(sa);
  cm_play(sb);
  cm_play(so);
  cm_process(out, 4);
  /* +60000 and -58000 meet at +2000, and the ordinary 2000 is added.  If
  ** either folded branch had been clipped to int16 (32767) the total would
  ** be about 1441, not 4000. */
  TASK_CHECK(abs(out[0] - 4000) <= 1);
  TASK_CHECK(abs(out[1] - 4000) <= 1);
  TASK_CHECK(out[2] == out[0]);
  TASK_CHECK(out[3] == out[1]);
  cm_destroy_source(sa);
  cm_destroy_source(sb);
  cm_destroy_source(so);
  return 0;
}
static int case_mix_gain_pan_after(void) {
  /* Gain and pan act on the retimed result.  Panning hard left kills the
  ** right channel and keeps the left. */
  static const cm_RetimeKnot k[] = {{0, 0}, {16, 8}};
  ConstState a = {0, 0, 0, 0};
  cm_Source *s;
  cm_Int16 out[16];
  cm_init(48000);
  s = make_const(30000, 16, k, 2, 8, 1., -1., &a);
  TASK_CHECK(s != NULL);
  cm_play(s);
  cm_process(out, 16);
  /* cell area = 30000*2 = 60000, clipped to 32767; right is panned away. */
  TASK_CHECK(out[0] == 32767);
  TASK_CHECK(out[1] == 0);
  TASK_CHECK(out[2] == 32767);
  TASK_CHECK(out[3] == 0);
  cm_destroy_source(s);
  return 0;
}

static int case_mix_rounding_midpoint(void) {
  /* L = 1, x(0) = 5, x(1) = 0: area = 2.5 rounds away from zero to 3. */
  static const cm_RetimeKnot k[] = {{0, 0}, {1, 1}};
  ConstState a = {0, 0, 0, 0}, b = {0, 0, 0, 0};
  cm_Source *sa, *sb;
  cm_Int16 out[4];
  cm_init(48000);
  sa = make_const(5, 1, k, 2, 1, 1., 0., &a);
  sb = make_const(-5, 1, k, 2, 1, 1., 0., &b);
  TASK_CHECK(sa != NULL && sb != NULL);
  cm_play(sa);
  cm_process(out, 2);
  TASK_CHECK(abs(out[0] - 3) <= 1);
  TASK_CHECK(abs(out[1] - 3) <= 1);
  cm_destroy_source(sa);
  cm_play(sb);
  cm_process(out, 2);
  TASK_CHECK(abs(out[0] - (-3)) <= 1);
  TASK_CHECK(abs(out[1] - (-3)) <= 1);
  cm_destroy_source(sb);
  return 0;
}

static int case_mix_final_clip(void) {
  /* Huge positive area clips only at the very end. */
  static const cm_RetimeKnot k[] = {{0, 0}, {2, 0}, {4, 2}};
  ConstState a = {0, 0, 0, 0};
  cm_Source *s;
  cm_Int16 out[4];
  cm_init(48000);
  s = make_const(30000, 4, k, 3, 2, 1., 0., &a);
  TASK_CHECK(s != NULL);
  cm_play(s);
  cm_process(out, 4);
  /* cell0 = dwell 30000*2 + [2,3] 30000 = 90000 -> clipped 32767. */
  TASK_CHECK(out[0] == 32767);
  TASK_CHECK(out[1] == 32767);
  /* cell1 covers the single source unit [3,4]: area 30000, halved to
  ** 15000.  This half is small enough that it must survive unclipped even
  ** though the other cell overflowed. */
  TASK_CHECK(out[2] == 15000);
  TASK_CHECK(out[3] == 15000);
  cm_destroy_source(s);
  return 0;
}static int case_mix_owns_udata_once(void) {
  /* Two retimed sources constructed from distinct udata both render. */
  static const cm_RetimeKnot k[] = {{0, 0}, {6, 3}, {12, 6}};
  State a = {0}, b = {0};
  int r1, r2;
  cm_init(48000);
  r1 = render_and_compare(k, 3, 12, 6, &a);
  r2 = render_and_compare(k, 3, 12, 6, &b);
  TASK_CHECK(r1 == 0);
  TASK_CHECK(r2 == 0);
  return 0;
}

/* -------------------------------------------------------------------------*/
/* lifecycle group                                                           */
/* -------------------------------------------------------------------------*/

static int case_bad_params_no_read(void) {
  /* Every rejected construction must leave the source untouched. */
  cm_SourceInfo info;
  State st;
  cm_Source *s;
  static const cm_RetimeKnot bad_order[] = {{0, 0}, {2, 1}, {2, 2}, {4, 3}};
  static const cm_RetimeKnot bad_span[] = {{0, 0}, {2, 1}};
  static const cm_RetimeKnot bad_range[] = {{0, 0}, {4, 2000000}};
  static const cm_RetimeKnot good[] = {{0, 0}, {4, 2}};

  cm_init(48000);
  info.handler = feed;
  info.udata = &st;
  info.samplerate = 48000;
  info.length = 4;

  (void) cm_get_error();   /* clear anything left over */

  st.reads = 0;
  st.rewinds = 0;
  st.destroys = 0;
  s = cm_new_retimed_source(&info, bad_order, 4, 2);
  TASK_CHECK(s == NULL);
  TASK_CHECK(cm_get_error() != NULL);
  TASK_CHECK(st.reads == 0 && st.rewinds == 0 && st.destroys == 0);

  s = cm_new_retimed_source(&info, bad_span, 2, 2);
  TASK_CHECK(s == NULL);
  TASK_CHECK(cm_get_error() != NULL);
  TASK_CHECK(st.reads == 0 && st.rewinds == 0);

  s = cm_new_retimed_source(&info, bad_range, 2, 2);
  TASK_CHECK(s == NULL);
  TASK_CHECK(cm_get_error() != NULL);
  TASK_CHECK(st.reads == 0 && st.rewinds == 0);

  /* Knots do not begin at 0. */
  {
    static const cm_RetimeKnot bad_start[] = {{1, 0}, {4, 2}};
    s = cm_new_retimed_source(&info, bad_start, 2, 2);
    TASK_CHECK(s == NULL);
    TASK_CHECK(cm_get_error() != NULL);
    TASK_CHECK(st.reads == 0 && st.rewinds == 0);
  }

  info.samplerate = 44100;
  s = cm_new_retimed_source(&info, good, 2, 2);
  TASK_CHECK(s == NULL);
  TASK_CHECK(cm_get_error() != NULL);
  TASK_CHECK(st.reads == 0 && st.rewinds == 0);

  info.samplerate = 48000;
  info.length = 0;
  s = cm_new_retimed_source(&info, good, 2, 2);
  TASK_CHECK(s == NULL);
  TASK_CHECK(st.reads == 0 && st.rewinds == 0);

  s = cm_new_retimed_source(&info, good, 1, 2);
  TASK_CHECK(s == NULL);
  TASK_CHECK(cm_get_error() != NULL);
  TASK_CHECK(st.reads == 0 && st.rewinds == 0);

  info.length = 4;
  s = cm_new_retimed_source(&info, good, 2, 0);
  TASK_CHECK(s == NULL);
  TASK_CHECK(cm_get_error() != NULL);
  TASK_CHECK(st.reads == 0 && st.rewinds == 0);

  return 0;
}

static int case_construction_reads_once(void) {
  static const cm_RetimeKnot k[] = {{0, 0}, {300, 200}, {520, 260}};
  State st = {0};
  cm_SourceInfo info;
  cm_Source *s;
  cm_Int16 out[4];

  cm_init(48000);
  info.handler = feed;
  info.udata = &st;
  info.samplerate = 48000;
  info.length = 520;
  s = cm_new_retimed_source(&info, k, 3, 260);
  TASK_CHECK(s != NULL);
  TASK_CHECK(st.rewinds == 1);
  TASK_CHECK(st.reads == 520);
  TASK_CHECK(st.chunk_max <= 256);
  TASK_CHECK(st.bad_events == 0);
  TASK_CHECK(cm_get_state(s) == CM_STATE_STOPPED);

  /* Playing reads nothing more from the source. */
  cm_play(s);
  cm_process(out, 4);
  TASK_CHECK(st.reads == 520);
  TASK_CHECK(st.chunk_max <= 256);
  cm_destroy_source(s);
  TASK_CHECK(st.destroys == 1);
  TASK_CHECK(st.reads == 520);
  return 0;
}

static int case_pause_and_stop_rewind(void) {
  static const cm_RetimeKnot k[] = {{0, 0}, {8, 4}, {16, 8}};
  State st = {0}, ref = {0};
  cm_SourceInfo info;
  cm_Source *s, *whole;
  cm_Int16 a0[4], a1[4], b[8], out[8];
  int i;

  cm_init(48000);
  info.handler = feed;
  info.samplerate = 48000;
  info.length = 16;

  info.udata = &ref;
  whole = cm_new_retimed_source(&info, k, 3, 8);
  TASK_CHECK(whole != NULL);
  cm_play(whole);
  cm_process(b, 8);            /* frames 0..3 of the reference */
  cm_destroy_source(whole);

  info.udata = &st;
  s = cm_new_retimed_source(&info, k, 3, 8);
  TASK_CHECK(s != NULL);
  cm_play(s);
  cm_process(a0, 4);           /* frames 0,1 */
  cm_pause(s);
  cm_process(out, 8);
  for (i = 0; i < 8; i++) TASK_CHECK(out[i] == 0);
  TASK_CHECK(cm_get_state(s) == CM_STATE_PAUSED);
  cm_play(s);
  cm_process(a1, 4);           /* frames 2,3 */
  for (i = 0; i < 4; i++) TASK_CHECK(a0[i] == b[i]);
  for (i = 0; i < 4; i++) TASK_CHECK(a1[i] == b[4 + i]);

  cm_stop(s);
  cm_process(out, 8);
  for (i = 0; i < 8; i++) TASK_CHECK(out[i] == 0);
  TASK_CHECK(cm_get_state(s) == CM_STATE_STOPPED);
  cm_play(s);                  /* replays from the baked start */
  cm_process(out, 8);
  for (i = 0; i < 8; i++) TASK_CHECK(out[i] == b[i]);
  TASK_CHECK(st.reads == 16);  /* never re-reads the source */
  cm_destroy_source(s);
  return 0;
}

static int case_natural_end(void) {
  static const cm_RetimeKnot k[] = {{0, 0}, {8, 4}, {16, 8}};
  State st = {0};
  cm_SourceInfo info;
  cm_Source *s;
  cm_Int16 out[8];
  int i;
  cm_init(48000);
  info.handler = feed;
  info.udata = &st;
  info.samplerate = 48000;
  info.length = 16;
  s = cm_new_retimed_source(&info, k, 3, 8);
  TASK_CHECK(s != NULL);
  cm_play(s);

  /* First half of the baked output. */
  cm_process(out, 8);
  TASK_CHECK(out[0] != 0 || out[1] != 0);
  TASK_CHECK(cm_get_state(s) == CM_STATE_PLAYING);

  /* Second half reaches the natural end; its samples must still be mixed
  ** before the source stops. */
  cm_process(out, 8);
  TASK_CHECK(out[0] != 0 || out[1] != 0);
  TASK_CHECK(cm_get_state(s) == CM_STATE_STOPPED);
  TASK_CHECK(st.reads == 16);

  /* Further processing emits silence. */
  cm_process(out, 8);
  for (i = 0; i < 8; i++) TASK_CHECK(out[i] == 0);

  TASK_CHECK(fabs(cm_get_length(s) - 8 / 48000.) < 1e-12);

  /* Natural end (unlike cm_stop) leaves the position at the end, so a new
  ** play continues from the beginning of the baked buffer. */
  cm_play(s);
  TASK_CHECK(cm_get_state(s) == CM_STATE_PLAYING);
  TASK_CHECK(st.reads == 16);
  cm_destroy_source(s);
  TASK_CHECK(st.destroys == 1);
  return 0;
}

static int case_chunked_output(void) {
  /* Rendering in odd-sized pieces must match one large call and the
  ** reference.  The source is long enough to cross the 512-sample internal
  ** recursion boundary. */
  static const cm_RetimeKnot k[] = {
    {0, 0}, {100, 40}, {140, 60}, {200, 30}, {300, 150}
  };
  State st = {0};
  cm_SourceInfo info;
  cm_Source *a, *b;
  cm_Int16 whole[300], piece[300];
  Ref ref;
  int frames = 150;
  int i, off;
  int ok = 1;

  cm_init(48000);
  info.handler = feed;
  info.udata = &st;
  info.samplerate = 48000;
  info.length = 300;

  if (!ref_build(&ref, k, 5, 300, frames)) return 1;

  a = cm_new_retimed_source(&info, k, 5, frames);
  TASK_CHECK(a != NULL);
  cm_play(a);
  cm_process(whole, frames * 2);
  cm_destroy_source(a);

  memset(&st, 0, sizeof(st));
  b = cm_new_retimed_source(&info, k, 5, frames);
  TASK_CHECK(b != NULL);
  cm_play(b);
  for (off = 0; off < frames * 2; ) {
    int n = (off % 10) + 2;   /* even, uneven frame counts */
    if (n > frames * 2 - off) n = frames * 2 - off;
    cm_process(piece + off, n);
    off += n;
  }
  cm_destroy_source(b);

  for (i = 0; i < frames * 2; i++) {
    if (whole[i] != piece[i]) ok = 0;
  }
  TASK_CHECK(ok);
  TASK_CHECK(compare(whole, &ref, frames) == 0);
  ref_free(&ref);
  return 0;
}

static int case_pitch_loop_rejected(void) {
  static const cm_RetimeKnot k[] = {{0, 0}, {8, 4}, {16, 8}};
  State st = {0};
  cm_SourceInfo info;
  cm_Source *s;
  cm_Int16 out[16];
  int r;

  cm_init(48000);
  info.handler = feed;
  info.udata = &st;
  info.samplerate = 48000;
  info.length = 16;
  s = cm_new_retimed_source(&info, k, 3, 8);
  TASK_CHECK(s != NULL);
  TASK_CHECK(cm_get_error() == NULL);

  cm_set_pitch(s, 2.);
  TASK_CHECK(cm_get_error() != NULL);

  cm_set_loop(s, 1);
  TASK_CHECK(cm_get_error() != NULL);

  /* Still behaves like pitch 1 and non-looping: render the single 8-frame
  ** output and then reach the natural end. */
  cm_play(s);
  cm_process(out, 4);    /* 2 of 8 frames */
  TASK_CHECK(cm_get_state(s) == CM_STATE_PLAYING);
  cm_process(out, 16);   /* the remaining 6 frames hit the natural end */
  TASK_CHECK(cm_get_state(s) == CM_STATE_STOPPED);
  cm_process(out, 4);
  for (r = 0; r < 4; r++) TASK_CHECK(out[r] == 0);
  TASK_CHECK(st.reads == 16);
  cm_destroy_source(s);
  TASK_CHECK(st.destroys == 1);
  return 0;
}

/* -------------------------------------------------------------------------*/
/* Registration                                                              */
/* -------------------------------------------------------------------------*/

const struct task_case task_cases[] = {
  {"integral", "identity", case_identity},
  {"integral", "two_x_compression", case_two_x_compression},
  {"integral", "fractional_intersections", case_fractional_intersections},
  {"integral", "forward_and_back", case_forward_and_back},
  {"integral", "dwell_segment", case_dwell_segment},
  {"integral", "negative_output", case_negative_output},
  {"integral", "upper_clip", case_upper_clip},
  {"integral", "lr_different", case_lr_different},
  {"integral", "ring_boundary_128", case_ring_boundary_128},
  {"mix", "wide_before_round", case_wide_before_round},
  {"mix", "two_sources_cancel", case_mix_two_sources},
  {"mix", "gain_pan_after", case_mix_gain_pan_after},
  {"mix", "rounding_midpoint", case_mix_rounding_midpoint},
  {"mix", "final_clip", case_mix_final_clip},
  {"mix", "owns_udata_once", case_mix_owns_udata_once},
  {"lifecycle", "bad_params_no_read", case_bad_params_no_read},
  {"lifecycle", "construction_reads_once", case_construction_reads_once},
  {"lifecycle", "pause_and_stop_rewind", case_pause_and_stop_rewind},
  {"lifecycle", "natural_end", case_natural_end},
  {"lifecycle", "chunked_output", case_chunked_output},
  {"lifecycle", "pitch_loop_rejected", case_pitch_loop_rejected},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

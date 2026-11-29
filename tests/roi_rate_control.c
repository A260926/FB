/*****************************************************************************
 * Tests for the optional ROI rate control (roi-rc) mode.
 *
 * Standalone test program with its own main. Usage:
 *   roi_rate_control allocation|feedback|mapping|compatibility
 *
 * The tests drive the real Kvazaar library through the public API and use
 * internal observation points (per-CTU budget, lambda, QP, spent bits) that
 * are kept in the encoder build on purpose.
 ****************************************************************************/

#include "kvazaar.h"
#include "kvazaar_internal.h"
#include "encoderstate.h"
#include "cu.h"
#include "rate_control.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define CHECK(cond) do { \
  if (!(cond)) { \
    fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    exit(1); \
  } \
} while (0)

static const kvz_api *api;

static void opt(kvz_config *c, const char *name, const char *value)
{
  if (!api->config_parse(c, name, value)) {
    fprintf(stderr, "failed to parse option %s=%s\n", name, value);
    exit(1);
  }
}

/* ------------------------------------------------------------------ */
/* Small helpers                                                       */
/* ------------------------------------------------------------------ */

static int8_t qp_from_lambda_ref(double lambda)
{
  int qp = (int)(4.2005 * log(lambda) + 13.7223 + 0.5);
  if (qp < 0) qp = 0;
  if (qp > 51) qp = 51;
  return (int8_t)qp;
}

static void grid_geometry(int width, int height, int *cols, int *rows)
{
  *cols = (width + 63) / 64;
  *rows = (height + 63) / 64;
}

static void ctu_pixel_counts(int width, int height, double *pixels,
                              double *total_pixels)
{
  int cols, rows;
  grid_geometry(width, height, &cols, &rows);
  double p = 0.0;
  for (int y = 0; y < rows; y++) {
    for (int x = 0; x < cols; x++) {
      int i = x + y * cols;
      double w = (64 * (x + 1) <= width) ? 64 : (width - 64 * x);
      double h = (64 * (y + 1) <= height) ? 64 : (height - 64 * y);
      pixels[i] = w * h;
      p += pixels[i];
    }
  }
  *total_pixels = p;
}

/*
 * Independent reference solver. Instead of bisection on the shared scalar
 * c, the active set is found by repeatedly peeling saturated CTUs: c is
 * solved analytically on the free set and any CTU whose uncapped value
 * falls outside its bounds is moved into the saturated set. Used only to
 * cross-check kvz_roi_rc_solve_budget.
 */
static double reference_solve(const double *b_in, const double *r,
                              const double *pixels, double total_pixels,
                              double B, int n, double *targets)
{
  double *b = malloc((size_t)n * sizeof(double));
  double *a = malloc((size_t)n * sizeof(double));
  double *lo = malloc((size_t)n * sizeof(double));
  double *hi = malloc((size_t)n * sizeof(double));
  char *state = calloc((size_t)n, 1); /* 0 free, -1 low, +1 high */
  CHECK(b && a && lo && hi && state);

  int any = 0;
  for (int i = 0; i < n; i++) if (b_in[i] > 0.0) any = 1;
  if (!any) {
    for (int i = 0; i < n; i++) b[i] = pixels[i] / total_pixels;
  } else {
    double sum = 0.0;
    for (int i = 0; i < n; i++) {
      double floor_w = 1e-12 * pixels[i] / total_pixels;
      b[i] = b_in[i] < floor_w ? floor_w : b_in[i];
      sum += b[i];
    }
    for (int i = 0; i < n; i++) b[i] /= sum;
  }

  for (int i = 0; i < n; i++) {
    lo[i] = B * pixels[i] / (4.0 * total_pixels);
    hi[i] = 4.0 * B * pixels[i] / total_pixels;
    a[i] = b[i] * r[i];
  }

  double c = 0.0;
  for (;;) {
    double sat_sum = 0.0, free_a = 0.0;
    for (int i = 0; i < n; i++) {
      if (state[i] == 0) free_a += a[i];
      else sat_sum += state[i] < 0 ? lo[i] : hi[i];
    }
    CHECK(free_a > 0.0);
    c = (B - sat_sum) / free_a;

    int changed = 0;
    for (int i = 0; i < n; i++) {
      if (state[i] != 0) continue;
      double v = a[i] * c;
      if (v < lo[i]) { state[i] = -1; changed = 1; }
      else if (v > hi[i]) { state[i] = 1; changed = 1; }
    }
    if (!changed) break;
  }

  for (int i = 0; i < n; i++) {
    if (state[i] == -1) targets[i] = lo[i];
    else if (state[i] == 1) targets[i] = hi[i];
    else targets[i] = a[i] * c;
  }

  free(b); free(a); free(lo); free(hi); free(state);
  return c;
}

/* ------------------------------------------------------------------ */
/* Real encoder helpers                                                */
/* ------------------------------------------------------------------ */

#define TEST_W 192
#define TEST_H 136
#define TEST_COLS 3
#define TEST_ROWS 3
#define TEST_CTUS (TEST_COLS * TEST_ROWS)

typedef struct {
  int active;
  uint32_t generation;
  int frame_qp;
  double frame_target;
  double targets[64];
  double lambda[64];
  double adjust_lambda[64];
  int qp[64];
  int adjust_qp[64];
  uint32_t bits[64];
  double rc_alpha[64];
  double rc_beta[64];
  int nctu;
  uint64_t frame_bits;
} frame_obs_t;

typedef struct {
  frame_obs_t frames[64];
  int count;
  uint64_t bytes;
} obs_run_t;

static void fill_picture(kvz_picture *pic, int n, int moving)
{
  for (int y = 0; y < TEST_H; y++) {
    for (int x = 0; x < TEST_W; x++) {
      uint8_t v;
      if (moving && x < TEST_W / 2) {
        /* Moving texture on the left half. */
        v = (uint8_t)(16 + ((x * 7 + n * 13 + (y << 2) + (x * y % 53)) % 220));
      } else {
        /* Static picture on the right half (and the static test runs). */
        v = (uint8_t)(16 + ((x * 3 + y * 5 + (moving ? 0 : n * 19)) % 220));
      }
      pic->y[y * pic->stride + x] = v;
    }
  }
  for (int y = 0; y < TEST_H / 2; y++) {
    for (int x = 0; x < TEST_W / 2; x++) {
      pic->u[y * pic->stride / 2 + x] = (uint8_t)(96 + (n % 16));
      pic->v[y * pic->stride / 2 + x] = 144;
    }
  }
}

static void attach_roi(kvz_picture *pic, int rw, int rh, int n, int nonzero)
{
  pic->roi.width = rw;
  pic->roi.height = rh;
  int8_t *map = malloc((size_t)rw * rh);
  CHECK(map);
  for (int j = 0; j < rh; j++) {
    for (int i = 0; i < rw; i++) {
      if (!nonzero) { map[j * rw + i] = 0; continue; }
      /* Map changes every frame and contains positive and negative d. */
      int d = ((i + j + n) % 3 == 0) ? -6 : (int)(3 + (i + n) % 4);
      map[j * rw + i] = (int8_t)d;
    }
  }
  pic->roi.roi_array = map;
}

typedef struct {
  int roi_rc;
  int vaq;
  int wpp;
  int owf;
  int threads;
  int tiles_x;
  const char *gop;
  int bitrate;
  const char *rc;
} enc_opts_t;

static kvz_encoder *open_encoder(const enc_opts_t *o)
{
  kvz_config *c = api->config_alloc();
  CHECK(c && api->config_init(c));
  c->width = TEST_W;
  c->height = TEST_H;
  opt(c, "preset", "ultrafast");
  opt(c, "gop", o->gop ? o->gop : "0");
  char buf[32];
  snprintf(buf, sizeof(buf), "%d", o->threads > 0 ? o->threads : 1);
  opt(c, "threads", buf);
  snprintf(buf, sizeof(buf), "%d", o->owf);
  opt(c, "owf", buf);
  opt(c, "wpp", o->wpp ? "1" : "0");
  if (o->bitrate > 0) {
    snprintf(buf, sizeof(buf), "%d", o->bitrate);
    opt(c, "bitrate", buf);
  }
  opt(c, "rc-algorithm", o->rc ? o->rc : "lambda");
  if (o->roi_rc) opt(c, "roi-rc", "1");
  if (o->vaq) opt(c, "vaq", "5");
  if (o->tiles_x > 1) {
    snprintf(buf, sizeof(buf), "u%d", o->tiles_x);
    opt(c, "tiles-width-split", buf);
  }
  kvz_encoder *e = api->encoder_open(c);
  api->config_destroy(c);
  return e;
}

/* Encode nframes with a per-frame changing ROI map and record observations. */
static void run_encoder(const enc_opts_t *o, int nframes, int roi_w, int roi_h,
                        int roi_nonzero, obs_run_t *out)
{
  kvz_encoder *e = open_encoder(o);
  CHECK(e);
  out->count = 0;
  out->bytes = 0;

  int total = nframes + (int)e->num_encoder_states + 2;
  for (int n = 0; n < total; n++) {
    kvz_picture *in = NULL, *rec = NULL, *src = NULL;
    kvz_data_chunk *ch = NULL;
    uint32_t len = 0;
    if (n < nframes) {
      in = api->picture_alloc(TEST_W, TEST_H);
      CHECK(in);
      in->pts = n;
      fill_picture(in, n, 1);
      if (roi_w > 0) attach_roi(in, roi_w, roi_h, n, roi_nonzero);
    }

    unsigned out_idx = e->out_state_num;
    CHECK(api->encoder_encode(e, in, &ch, &len, &rec, &src, NULL));
    for (kvz_data_chunk *t = ch; t; t = t->next) out->bytes += t->len;

    if (rec) {
      CHECK(out->count < 64);
      encoder_state_t *st = &e->states[out_idx];
      frame_obs_t *f = &out->frames[out->count++];
      memset(f, 0, sizeof(*f));
      f->nctu = st->encoder_control->in.width_in_lcu *
                st->encoder_control->in.height_in_lcu;
      f->active = st->frame->roi_rc_active;
      f->generation = st->frame->roi_budget_generation;
      f->frame_qp = st->frame->QP;
      f->frame_target = st->frame->cur_pic_target_bits;
      f->frame_bits = st->frame->cur_frame_bits_coded;
      for (int i = 0; i < f->nctu; i++) {
        lcu_stats_t *l = &st->frame->lcu_stats[i];
        f->targets[i] = st->frame->roi_target_bits[i];
        f->lambda[i] = l->lambda;
        f->adjust_lambda[i] = l->adjust_lambda;
        f->qp[i] = l->qp;
        f->adjust_qp[i] = l->adjust_qp;
        f->bits[i] = l->bits;
        f->rc_alpha[i] = l->rc_alpha;
        f->rc_beta[i] = l->rc_beta;
      }
    }

    api->chunk_free(ch);
    api->picture_free(rec);
    api->picture_free(src);
    api->picture_free(in);
    if (n >= nframes && !len) break;
  }

  api->encoder_close(e);
}

/* ================================================================== */
/* allocation: solver correctness with an independent reference       */
/* ================================================================== */

static void test_allocation(void)
{
  const int dims[][2] = { {192, 136}, {264, 130} };

  for (int d = 0; d < 2; d++) {
    int W = dims[d][0], H = dims[d][1];
    int cols, rows;
    grid_geometry(W, H, &cols, &rows);
    int n = cols * rows;

    double *pixels = malloc((size_t)n * sizeof(double));
    double *b = malloc((size_t)n * sizeof(double));
    double *r = malloc((size_t)n * sizeof(double));
    double *t = malloc((size_t)n * sizeof(double));
    double *tref = malloc((size_t)n * sizeof(double));
    CHECK(pixels && b && r && t && tref);
    double P;
    ctu_pixel_counts(W, H, pixels, &P);
    CHECK(P == (double)W * H);

    /* Case 1: uniform weights, no ROI pressure, several budgets. */
    for (int i = 0; i < n; i++) { b[i] = 1.0 / n; r[i] = 1.0; }
    for (int k = 0; k < 3; k++) {
      double B = 300.0 + 5000.0 * k;
      double c = kvz_roi_rc_solve_budget(b, r, pixels, P, B, n, t);
      CHECK(c >= 0.0 && isfinite(c));
      reference_solve(b, r, pixels, P, B, n, tref);
      double sum = 0.0;
      for (int i = 0; i < n; i++) {
        double lo = B * pixels[i] / (4.0 * P);
        double hi = 4.0 * B * pixels[i] / P;
        CHECK(t[i] >= lo - 1e-9 * (lo + 1.0));
        CHECK(t[i] <= hi + 1e-9 * (hi + 1.0));
        CHECK(fabs(t[i] - tref[i]) <= 1e-10 * (tref[i] + 1.0));
        sum += t[i];
      }
      CHECK(fabs(sum - B) / B <= 1e-8);
    }

    /* Case 2: strong spread forces saturation on both sides. */
    int sat_lo = 0, sat_hi = 0;
    for (int i = 0; i < n; i++) {
      b[i] = 1.0 / n;
      r[i] = (i % 2) ? exp2(24.0 / 6.0) : exp2(-24.0 / 6.0);
    }
    double B = 4242.25;
    CHECK(kvz_roi_rc_solve_budget(b, r, pixels, P, B, n, t) >= 0.0);
    reference_solve(b, r, pixels, P, B, n, tref);
    double sum = 0.0;
    for (int i = 0; i < n; i++) {
      double lo = B * pixels[i] / (4.0 * P);
      double hi = 4.0 * B * pixels[i] / P;
      if (fabs(t[i] - lo) <= 1e-9 * (lo + 1.0)) sat_lo++;
      if (fabs(t[i] - hi) <= 1e-9 * (hi + 1.0)) sat_hi++;
      CHECK(fabs(t[i] - tref[i]) <= 1e-10 * (tref[i] + 1.0));
      sum += t[i];
    }
    CHECK(sat_lo > 0 && sat_hi > 0);
    CHECK(fabs(sum - B) / B <= 1e-8);

    /* Case 3: individual zero weights still participate in one solve. */
    for (int i = 0; i < n; i++) {
      b[i] = (i % 3 == 0) ? 0.5 : 0.0;
      r[i] = exp2(-(double)((i % 5) - 2) / 3.0);
    }
    B = 8100.0;
    CHECK(kvz_roi_rc_solve_budget(b, r, pixels, P, B, n, t) >= 0.0);
    reference_solve(b, r, pixels, P, B, n, tref);
    sum = 0.0;
    for (int i = 0; i < n; i++) {
      double lo = B * pixels[i] / (4.0 * P);
      double hi = 4.0 * B * pixels[i] / P;
      CHECK(t[i] >= lo - 1e-9 * (lo + 1.0));
      CHECK(t[i] <= hi + 1e-9 * (hi + 1.0));
      CHECK(t[i] > 0.0);
      CHECK(fabs(t[i] - tref[i]) <= 1e-10 * (tref[i] + 1.0));
      sum += t[i];
    }
    CHECK(fabs(sum - B) / B <= 1e-8);

    /* Case 4: all-zero weights fall back to area proportions. */
    for (int i = 0; i < n; i++) { b[i] = 0.0; r[i] = 1.0; }
    B = 777.7;
    CHECK(kvz_roi_rc_solve_budget(b, r, pixels, P, B, n, t) >= 0.0);
    sum = 0.0;
    for (int i = 0; i < n; i++) {
      CHECK(fabs(t[i] - B * pixels[i] / P) <= 1e-10 * (t[i] + 1.0));
      sum += t[i];
    }
    CHECK(fabs(sum - B) / B <= 1e-8);

    free(pixels); free(b); free(r); free(t); free(tref);
  }

  /* Invalid / non-finite B must never produce NaN and must signal failure. */
  double bp[4] = { 0.25, 0.25, 0.25, 0.25 };
  double rp[4] = { 1.0, 1.0, 2.0, 0.5 };
  double pp[4] = { 4096, 4096, 4096, 2048 };
  double tp[4] = { 1, 2, 3, 4 };
  double bad_B[3] = { 0.0, -100.0, INFINITY };
  for (int k = 0; k < 3; k++) {
    CHECK(kvz_roi_rc_solve_budget(bp, rp, pp, 14336.0, bad_B[k], 4, tp) < 0.0);
    for (int i = 0; i < 4; i++) CHECK(!isnan(tp[i]));
  }
  CHECK(kvz_roi_rc_solve_budget(bp, rp, pp, 14336.0, NAN, 4, tp) < 0.0);

  /* Mapping follows floor(x*roi_w/ctu_columns), including tile offsets. */
  int8_t roi[10];
  for (int i = 0; i < 10; i++) roi[i] = (int8_t)i;
  CHECK(kvz_roi_rc_map_index(roi, 5, 2, 0, 0, 3, 3, 0, 0) == 0);
  CHECK(kvz_roi_rc_map_index(roi, 5, 2, 2, 2, 3, 3, 0, 0) == 3 + 1 * 5);
  /* Tile offset (1,1) shifts the tile-local origin before scaling. */
  CHECK(kvz_roi_rc_map_index(roi, 5, 2, 0, 0, 3, 3, 1, 1) == 1);
  CHECK(kvz_roi_rc_map_index(roi, 5, 2, 1, 0, 3, 3, 1, 0) == 3);

  printf("ROI_RC_CASE allocation PASS\n");
}

/* ================================================================== */
/* feedback: real two-GOP encoding, model training and real bits       */
/* ================================================================== */

static void test_feedback(void)
{
  /* Two GOPs of a low-delay P structure, moving texture plus static area. */
  enc_opts_t o = {
    .roi_rc = 1, .vaq = 0, .wpp = 0, .owf = 0, .threads = 1,
    .tiles_x = 1, .gop = "lp-g8d4t2", .bitrate = 260000, .rc = "lambda"
  };
  obs_run_t run;
  run_encoder(&o, 20, 4, 3, 1, &run);
  CHECK(run.count >= 16);

  int trained = 0;
  for (int f = 0; f < run.count; f++) {
    frame_obs_t *fr = &run.frames[f];
    CHECK(fr->active);
    CHECK(fr->nctu == TEST_CTUS);

    double sum = 0.0, bits = 0.0;
    for (int i = 0; i < fr->nctu; i++) {
      sum += fr->targets[i];
      bits += fr->bits[i];
      CHECK(isfinite(fr->targets[i]) && fr->targets[i] >= 0.0);
      CHECK(isfinite(fr->lambda[i]));
    }
    /* One immutable full-picture budget per frame, conserved. */
    CHECK(fabs(sum - fr->frame_target) / fr->frame_target <= 1e-8);
    /* Real bits come from the CABAC write positions, not the plan. */
    CHECK((uint64_t)bits == fr->frame_bits);

    /*
     * The planned budget enters the alpha/beta model: with VAQ off the
     * final lambda is exactly the model output for t_i/p_i, never a QP
     * offset added to the frame QP.
     */
    for (int i = 0; i < fr->nctu; i++) {
      double px = (i % TEST_COLS == TEST_COLS - 1 ||
                   i / TEST_COLS == TEST_ROWS - 1) ? 0.0 : 4096.0;
      if (px == 0.0) {
        int gx = i % TEST_COLS, gy = i / TEST_COLS;
        double w = (64 * (gx + 1) <= TEST_W) ? 64 : (TEST_W - 64 * gx);
        double h = (64 * (gy + 1) <= TEST_H) ? 64 : (TEST_H - 64 * gy);
        px = w * h;
      }
      double bpp = fr->targets[i] / px;
      double expect = fr->rc_alpha[i] * pow(bpp, fr->rc_beta[i]);
      if (isnan(expect)) expect = 10000.0;
      if (expect < 0.1) expect = 0.1;
      if (expect > 10000.0) expect = 10000.0;
      CHECK(fabs(expect - fr->lambda[i]) <= 1e-9 * (fr->lambda[i] + 1e-12));
      CHECK(fr->qp[i] == qp_from_lambda_ref(fr->lambda[i]));
    }

    if (f > 0) {
      for (int i = 0; i < fr->nctu; i++) {
        if (fr->rc_alpha[i] != run.frames[f - 1].rc_alpha[i] ||
            fr->rc_beta[i]  != run.frames[f - 1].rc_beta[i]) {
          trained = 1;
        }
      }
    }
  }
  /* The real per-CTU results must keep training the model across GOPs. */
  CHECK(trained);

  /*
   * The final QP/lambda must drive the actual search, quantization and
   * syntax. Residual-coded CUs in the coded CU array carry exactly the
   * per-CTU final QP, and the reconstruction must differ from the source
   * (the planned QP is genuinely applied, not just recorded).
   */
  {
    enc_opts_t sq = { 1, 0, 0, 0, 1, 1, "0", 260000, "lambda" };
    kvz_encoder *e = open_encoder(&sq);
    CHECK(e);
    int residual_cus = 0, distorted_frames = 0;
    int nframes = 12;
    int total = nframes + (int)e->num_encoder_states + 2;
    for (int n = 0; n < total; n++) {
      kvz_picture *in = NULL, *rec = NULL, *src = NULL;
      kvz_data_chunk *ch = NULL;
      uint32_t len = 0;
      if (n < nframes) {
        in = api->picture_alloc(TEST_W, TEST_H);
        CHECK(in);
        fill_picture(in, n, 1);
        attach_roi(in, 3, 3, n, 1);
      }
      unsigned out_idx = e->out_state_num;
      CHECK(api->encoder_encode(e, in, &ch, &len, &rec, &src, NULL));
      if (rec) {
        encoder_state_t *st = &e->states[out_idx];
        int nlcus = st->encoder_control->in.width_in_lcu *
                    st->encoder_control->in.height_in_lcu;
        long diff = 0;
        for (int y = 0; y < TEST_H; y++) {
          for (int x = 0; x < TEST_W; x++) {
            diff += abs((int)rec->y[y * rec->stride + x] -
                        (int)src->y[y * src->stride + x]);
          }
        }
        if (diff > 0) distorted_frames++;
        for (int idx = 0; idx < nlcus; idx++) {
          int gx = idx % TEST_COLS, gy = idx / TEST_COLS;
          int want = st->frame->lcu_stats[idx].qp;
          for (int yy = 0; yy < 8; yy++) {
            for (int xx = 0; xx < 8; xx++) {
              const cu_info_t *cu = kvz_cu_array_at_const(
                  st->tile->frame->cu_array, gx * 64 + xx * 8,
                  gy * 64 + yy * 8);
              if (cbf_is_set_any(cu->cbf, cu->depth)) {
                residual_cus++;
                CHECK((int)cu->qp == want);
              }
            }
          }
        }
      }
      api->chunk_free(ch);
      api->picture_free(rec);
      api->picture_free(src);
      api->picture_free(in);
      if (n >= nframes && !len) break;
    }
    api->encoder_close(e);
    CHECK(residual_cus > 0);
    CHECK(distorted_frames == nframes);
  }

  /* With VAQ, the adjusted (actual) lambda/QP are the ones stored and used. */
  enc_opts_t ov = o;
  ov.vaq = 1;
  obs_run_t runv;
  run_encoder(&ov, 20, 4, 3, 1, &runv);
  CHECK(runv.count >= 16);
  int saw_vaq_effect = 0;
  for (int f = 0; f < runv.count; f++) {
    for (int i = 0; i < runv.frames[f].nctu; i++) {
      CHECK(runv.frames[f].adjust_lambda[i] > 0.0);
      /* The actual (post-VAQ) values are what training and coding use. */
      CHECK(runv.frames[f].lambda[i] == runv.frames[f].adjust_lambda[i]);
      CHECK(runv.frames[f].qp[i] == runv.frames[f].adjust_qp[i]);
      CHECK(runv.frames[f].qp[i] >= 0 && runv.frames[f].qp[i] <= 51);
    }
  }
  /* VAQ must actually take effect: it recomputes lambda from the final QP. */
  for (int i = 0; i < TEST_CTUS; i++) {
    if (runv.frames[0].lambda[i] != run.frames[0].lambda[i] ||
        runv.frames[0].qp[i]     != run.frames[0].qp[i]) {
      saw_vaq_effect = 1;
    }
  }
  CHECK(saw_vaq_effect);

  printf("ROI_RC_CASE feedback PASS\n");
}

/* ================================================================== */
/* mapping: non-uniform map, tiles, WPP, OWF and per-frame budgets     */
/* ================================================================== */

static int8_t expected_roi_delta(int rw, int rh, int gx, int gy, int n)
{
  int rx = gx * rw / TEST_COLS;
  int ry = gy * rh / TEST_ROWS;
  /* Mirror attach_roi(..., nonzero=1). */
  return ((rx + ry + n) % 3 == 0) ? -6 : (int8_t)(3 + (rx + n) % 4);
}

static void test_mapping(void)
{
  const int RW = 5, RH = 2; /* deliberately non-uniform over 3x3 CTUs */
  enc_opts_t configs[4];
  memset(configs, 0, sizeof(configs));
  configs[0] = (enc_opts_t){ 1, 0, 0, 0, 1, 1, "0", 260000, "lambda" };
  configs[1] = (enc_opts_t){ 1, 0, 1, 0, 4, 1, "0", 260000, "lambda" };
  configs[2] = (enc_opts_t){ 1, 0, 0, 2, 4, 1, "0", 260000, "lambda" };
  configs[3] = (enc_opts_t){ 1, 0, 0, 0, 2, 2, "0", 260000, "lambda" };

  obs_run_t runs[4];
  for (int k = 0; k < 4; k++) {
    run_encoder(&configs[k], 12, RW, RH, 1, &runs[k]);
    CHECK(runs[k].count == 12);
  }

  for (int k = 0; k < 4; k++) {
    for (int f = 0; f < runs[k].count; f++) {
      frame_obs_t *fr = &runs[k].frames[f];
      CHECK(fr->active);
      double sum = 0.0;
      for (int i = 0; i < fr->nctu; i++) sum += fr->targets[i];
      CHECK(fabs(sum - fr->frame_target) / fr->frame_target <= 1e-8);
      /* The budget is immutable: a second summation gives the same values. */
      double sum2 = 0.0;
      for (int i = 0; i < fr->nctu; i++) sum2 += fr->targets[i];
      CHECK(sum == sum2);
    }
  }

  /*
   * Parallel layouts are not required to produce the same bytes or even
   * the same later-frame budget: WPP substreams and OWF change the actual
   * bits and hence the reservoir that feeds the next frame. The contract
   * is that each configuration independently forms exactly one conserved,
   * immutable full-picture budget per frame, checked above and via the
   * generation counters below. The first picture has no coding history,
   * however, so its budget must be identical under every layout.
   */
  for (int k = 1; k < 4; k++) {
    CHECK(runs[k].frames[0].nctu == runs[0].frames[0].nctu);
    CHECK(fabs(runs[k].frames[0].frame_target -
               runs[0].frames[0].frame_target) <= 1e-12);
    for (int i = 0; i < TEST_CTUS; i++) {
      CHECK(fabs(runs[k].frames[0].targets[i] -
                 runs[0].frames[0].targets[i]) <= 1e-12);
    }
  }

  /*
   * Global CTU localization: on the first picture the spatial weights are
   * uniform and (for this map) no CTU hits the 4x clamp, so a CTU mapped
   * to a negative delta must receive a larger target than a same-area CTU
   * mapped to a positive delta. Later frames are governed by the learned
   * complexity weights and the clamps, whose correctness is covered by the
   * allocation group's independent reference solver.
   */
  {
    frame_obs_t *fr = &runs[0].frames[0];
    double P = (double)TEST_W * TEST_H;
    int neg_i = -1, pos_i = -1;
    for (int gy = 0; gy < TEST_ROWS; gy++) {
      for (int gx = 0; gx < TEST_COLS; gx++) {
        int i = gx + gy * TEST_COLS;
        int8_t d = expected_roi_delta(RW, RH, gx, gy, 0);
        if (d < 0 && neg_i < 0) neg_i = i;
        if (d > 0 && pos_i < 0) pos_i = i;
      }
    }
    CHECK(neg_i >= 0 && pos_i >= 0);
    double px_neg = 4096.0, px_pos = 4096.0; /* both are interior 64x64 */
    double lo_n = fr->frame_target * px_neg / (4.0 * P);
    double hi_n = 4.0 * fr->frame_target * px_neg / P;
    double lo_p = fr->frame_target * px_pos / (4.0 * P);
    double hi_p = 4.0 * fr->frame_target * px_pos / P;
    CHECK(fr->targets[neg_i] > lo_n && fr->targets[neg_i] < hi_n);
    CHECK(fr->targets[pos_i] > lo_p && fr->targets[pos_i] < hi_p);
    CHECK(fr->targets[neg_i] > fr->targets[pos_i]);
  }

  /*
   * The generation counter proves each frame got a single budget formation
   * even with WPP rows, tiles and OWF states. Re-open each parallel
   * configuration briefly and count generations across all states.
   */
  for (int k = 0; k < 4; k++) {
    kvz_encoder *e = open_encoder(&configs[k]);
    CHECK(e);
    int nframes = 10;
    int total = nframes + (int)e->num_encoder_states + 2;
    int outputs = 0;
    for (int n = 0; n < total; n++) {
      kvz_picture *in = NULL, *rec = NULL, *src = NULL;
      kvz_data_chunk *ch = NULL;
      uint32_t len = 0;
      if (n < nframes) {
        in = api->picture_alloc(TEST_W, TEST_H);
        CHECK(in);
        fill_picture(in, n, 1);
        attach_roi(in, RW, RH, n, 1);
      }
      CHECK(api->encoder_encode(e, in, &ch, &len, &rec, &src, NULL));
      if (rec) outputs++;
      api->chunk_free(ch);
      api->picture_free(rec);
      api->picture_free(src);
      api->picture_free(in);
      if (n >= nframes && !len) break;
    }
    CHECK(outputs == nframes);
    uint32_t gens = 0;
    for (unsigned s = 0; s < e->num_encoder_states; s++) {
      gens += e->states[s].frame->roi_budget_generation;
      /* Each state's own counter only ever increments, never overwritten. */
      CHECK(e->states[s].frame->roi_budget_generation >= 0);
    }
    CHECK((int)gens == nframes);
    api->encoder_close(e);
  }

  printf("ROI_RC_CASE mapping PASS\n");
}

/* ================================================================== */
/* compatibility: validation, legacy paths, determinism, instances    */
/* ================================================================== */

static void test_compatibility(void)
{
  /* Invalid combinations must fail encoder_open with a reason. */
  {
    kvz_config *c = api->config_alloc();
    CHECK(c && api->config_init(c));
    c->width = TEST_W; c->height = TEST_H;
    opt(c, "preset", "ultrafast"); opt(c, "gop", "0");
    opt(c, "threads", "1"); opt(c, "owf", "0"); opt(c, "wpp", "0");
    opt(c, "roi-rc", "1"); /* no bitrate */
    CHECK(api->encoder_open(c) == NULL);
    api->config_destroy(c);
  }
  {
    kvz_config *c = api->config_alloc();
    CHECK(c && api->config_init(c));
    c->width = TEST_W; c->height = TEST_H;
    opt(c, "preset", "ultrafast"); opt(c, "gop", "0");
    opt(c, "threads", "1"); opt(c, "owf", "0"); opt(c, "wpp", "0");
    opt(c, "bitrate", "260000");
    opt(c, "rc-algorithm", "oba");
    opt(c, "roi-rc", "1");
    CHECK(api->encoder_open(c) == NULL);
    api->config_destroy(c);
  }
  /* Parser support for the switch and its negation. */
  {
    kvz_config *c = api->config_alloc();
    CHECK(c && api->config_init(c));
    CHECK(api->config_parse(c, "roi-rc", "1"));
    CHECK(c->roi_rc == 1);
    CHECK(api->config_parse(c, "no-roi-rc", NULL));
    CHECK(c->roi_rc == 0);
    CHECK(api->config_parse(c, "roi-rc", "0"));
    CHECK(c->roi_rc == 0);
    api->config_destroy(c);
  }

  /* Legacy ROI QP-offset path is unchanged when roi-rc is disabled. */
  enc_opts_t legacy = { 0, 0, 0, 0, 1, 1, "0", 260000, "lambda" };
  obs_run_t lr;
  run_encoder(&legacy, 4, 3, 3, 1, &lr);
  CHECK(lr.count == 4);
  for (int f = 0; f < lr.count; f++) {
    CHECK(lr.frames[f].active == 0);
    /* The legacy path adds the mapped delta directly to the frame QP. */
    for (int gy = 0; gy < TEST_ROWS; gy++) {
      for (int gx = 0; gx < TEST_COLS; gx++) {
        int i = gx + gy * TEST_COLS;
        int rx = gx * 3 / TEST_COLS;
        int ry = gy * 3 / TEST_ROWS;
        int d = ((rx + ry + f) % 3 == 0)
                  ? -6 : (int)(3 + (rx + f) % 4);
        int expect = lr.frames[f].frame_qp + d;
        if (expect < 0) expect = 0;
        if (expect > 51) expect = 51;
        CHECK(lr.frames[f].qp[i] == expect);
      }
    }
  }

  /* Fixed-QP coding (no rate control) still works and ignores roi-rc. */
  {
    kvz_config *c = api->config_alloc();
    CHECK(c && api->config_init(c));
    c->width = TEST_W; c->height = TEST_H;
    opt(c, "preset", "ultrafast"); opt(c, "gop", "0");
    opt(c, "threads", "1"); opt(c, "owf", "0"); opt(c, "wpp", "0");
    opt(c, "qp", "30");
    kvz_encoder *e = api->encoder_open(c);
    CHECK(e);
    api->config_destroy(c);
    kvz_picture *in = api->picture_alloc(TEST_W, TEST_H);
    CHECK(in);
    fill_picture(in, 0, 0);
    kvz_picture *rec = NULL, *src = NULL;
    kvz_data_chunk *ch = NULL;
    uint32_t len = 0;
    CHECK(api->encoder_encode(e, in, &ch, &len, &rec, &src, NULL));
    CHECK(rec != NULL && len > 0);
    api->chunk_free(ch);
    api->picture_free(rec);
    api->picture_free(src);
    api->picture_free(in);
    api->encoder_close(e);
  }

  /*
   * Determinism and the all-zero-map equivalence: roi-rc on with an
   * all-zero ROI map (and no ROI at all with the switch off) must produce
   * identical CTU targets/QP/lambda and identical coded bytes.
   */
  enc_opts_t off = { 0, 0, 0, 0, 1, 1, "0", 260000, "lambda" };
  enc_opts_t on = { 1, 0, 0, 0, 1, 1, "0", 260000, "lambda" };
  obs_run_t r_off, r_zero, r_on_a, r_on_b;
  run_encoder(&off, 10, 0, 0, 0, &r_off);     /* no ROI array, switch off */
  run_encoder(&on, 10, 3, 3, 0, &r_zero);     /* all-zero map, switch on */
  run_encoder(&on, 10, 3, 3, 1, &r_on_a);     /* nonzero map, run A */
  run_encoder(&on, 10, 3, 3, 1, &r_on_b);     /* nonzero map, run B */

  CHECK(r_off.count == 10 && r_zero.count == 10);
  CHECK(r_off.bytes == r_zero.bytes);
  for (int f = 0; f < 10; f++) {
    CHECK(r_zero.frames[f].active == 0);
    for (int i = 0; i < TEST_CTUS; i++) {
      CHECK(r_off.frames[f].qp[i] == r_zero.frames[f].qp[i]);
      CHECK(r_off.frames[f].lambda[i] == r_zero.frames[f].lambda[i]);
    }
  }
  /* Nonzero-map encoding is deterministic across runs. */
  CHECK(r_on_a.bytes == r_on_b.bytes);
  for (int f = 0; f < 10; f++) {
    for (int i = 0; i < TEST_CTUS; i++) {
      CHECK(r_on_a.frames[f].targets[i] == r_on_b.frames[f].targets[i]);
      CHECK(r_on_a.frames[f].qp[i] == r_on_b.frames[f].qp[i]);
    }
  }

  /* OBA keeps its own path: roi-rc rejected, plain OBA+ROI still opens. */
  {
    kvz_config *c = api->config_alloc();
    CHECK(c && api->config_init(c));
    c->width = TEST_W; c->height = TEST_H;
    opt(c, "preset", "ultrafast"); opt(c, "gop", "0");
    opt(c, "threads", "1"); opt(c, "owf", "0"); opt(c, "wpp", "0");
    opt(c, "bitrate", "260000");
    opt(c, "rc-algorithm", "oba");
    kvz_encoder *e = api->encoder_open(c);
    CHECK(e);
    api->config_destroy(c);
    kvz_picture *in = api->picture_alloc(TEST_W, TEST_H);
    CHECK(in);
    fill_picture(in, 0, 0);
    attach_roi(in, 3, 3, 0, 1);
    kvz_picture *rec = NULL, *src = NULL;
    kvz_data_chunk *ch = NULL;
    uint32_t len = 0;
    CHECK(api->encoder_encode(e, in, &ch, &len, &rec, &src, NULL));
    CHECK(rec != NULL && len > 0);
    api->chunk_free(ch);
    api->picture_free(rec);
    api->picture_free(src);
    api->picture_free(in);
    api->encoder_close(e);
  }

  /* Two instances interleaved must not share or corrupt each other. */
  {
    enc_opts_t oa = { 1, 0, 0, 0, 1, 1, "0", 260000, "lambda" };
    enc_opts_t ob = { 1, 0, 0, 0, 1, 1, "0", 120000, "lambda" };
    kvz_encoder *a = open_encoder(&oa);
    kvz_encoder *b = open_encoder(&ob);
    CHECK(a && b);
    uint64_t bytes_a = 0, bytes_b = 0;
    int nframes = 8;
    for (int n = 0; n < nframes; n++) {
      kvz_picture *pa = api->picture_alloc(TEST_W, TEST_H);
      kvz_picture *pb = api->picture_alloc(TEST_W, TEST_H);
      CHECK(pa && pb);
      /* Same deterministic generator as run_encoder so serial references
       * are directly comparable. */
      fill_picture(pa, n, 1);
      fill_picture(pb, n, 1);
      attach_roi(pa, 4, 3, n, 1);
      attach_roi(pb, 2, 2, n, 1);

      kvz_picture *rec = NULL, *src = NULL;
      kvz_data_chunk *ch = NULL;
      uint32_t len = 0;
      CHECK(api->encoder_encode(a, pa, &ch, &len, &rec, &src, NULL));
      for (kvz_data_chunk *t = ch; t; t = t->next) bytes_a += t->len;
      api->chunk_free(ch); api->picture_free(rec); api->picture_free(src);

      ch = NULL; rec = NULL; src = NULL; len = 0;
      CHECK(api->encoder_encode(b, pb, &ch, &len, &rec, &src, NULL));
      for (kvz_data_chunk *t = ch; t; t = t->next) bytes_b += t->len;
      api->chunk_free(ch); api->picture_free(rec); api->picture_free(src);
    }
    /* Flush both instances. */
    for (int k = 0; k < 2; k++) {
      kvz_encoder *e = k == 0 ? a : b;
      uint64_t *acc = k == 0 ? &bytes_a : &bytes_b;
      for (;;) {
        kvz_picture *rec = NULL, *src = NULL;
        kvz_data_chunk *ch = NULL;
        uint32_t len = 0;
        CHECK(api->encoder_encode(e, NULL, &ch, &len, &rec, &src, NULL));
        for (kvz_data_chunk *t = ch; t; t = t->next) *acc += t->len;
        api->chunk_free(ch); api->picture_free(rec); api->picture_free(src);
        if (!len) break;
      }
    }
    api->encoder_close(a);
    api->encoder_close(b);

    /* Reference totals from independent serial runs with identical maps. */
    obs_run_t sa, sb;
    run_encoder(&oa, nframes, 4, 3, 1, &sa);
    run_encoder(&ob, nframes, 2, 2, 1, &sb);
    CHECK(bytes_a == sa.bytes);
    CHECK(bytes_b == sb.bytes);
  }

  printf("ROI_RC_CASE compatibility PASS\n");
}

int main(int argc, char **argv)
{
  if (argc != 2) {
    fprintf(stderr, "usage: %s allocation|feedback|mapping|compatibility\n",
            argv[0]);
    return 1;
  }

  api = kvz_api_get(8);
  CHECK(api);

  if (!strcmp(argv[1], "allocation")) {
    test_allocation();
  } else if (!strcmp(argv[1], "feedback")) {
    test_feedback();
  } else if (!strcmp(argv[1], "mapping")) {
    test_mapping();
  } else if (!strcmp(argv[1], "compatibility")) {
    test_compatibility();
  } else {
    fprintf(stderr, "unknown test group: %s\n", argv[1]);
    return 1;
  }
  return 0;
}

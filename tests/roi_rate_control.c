/*****************************************************************************
 * tests/roi_rate_control.c
 *
 * Standalone contract tests for the optional --roi-rc mode.
 *
 * Provides its own main() and accepts one group name:
 *   allocation     - pure budget solver vs an independent reference solver
 *   feedback       - real encodes: plan -> model -> QP -> reconstruction and
 *                    real bits / final lambda feeding the next training step
 *   mapping        - non-uniform ROI maps, tiles, WPP and OWF: one complete
 *                    frame budget per frame with correct global CTU mapping
 *   compatibility  - invalid combinations, fixed QP, legacy ROI usage,
 *                    deterministic streams and interleaved encoder instances
 *
 * Each group prints "ROI_RC_CASE <group> PASS" only after every assertion
 * succeeds.  Built by devcheck/target.sh against devcheck/build/libkvazaar.a
 * with the internal roi_rc observation points.
 ****************************************************************************/

/* The compatibility group shells out to the built CLI (popen/pclose); expose
 * the POSIX declarations even when compiled with strict -std=c99 on glibc. */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "kvazaar.h"
#include "roi_rc.h"
#include "global.h"  /* MIN / MAX / CLIP */

#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const kvz_api *api;

#define ROI_TEST_W 192
#define ROI_TEST_H 136
#define ROI_TEST_COLS 3
#define ROI_TEST_ROWS 3
#define ROI_TEST_NCTU (ROI_TEST_COLS * ROI_TEST_ROWS)

#define CHECK(cond) do { \
  if (!(cond)) { \
    fprintf(stderr, "ROI_RC_TEST ASSERT failed %s:%d: %s\n", \
            __FILE__, __LINE__, #cond); \
    return 0; \
  } \
} while (0)

static int opt(kvz_config *c, const char *name, const char *value)
{
  return api->config_parse(c, name, value);
}

static kvz_config *new_rc_config(int W, int H, int bitrate, int roi_rc)
{
  kvz_config *c = api->config_alloc();
  if (!c || !api->config_init(c)) return NULL;
  char num[32];
  snprintf(num, sizeof(num), "%d", W);
  if (!opt(c, "width", num)) { api->config_destroy(c); return NULL; }
  snprintf(num, sizeof(num), "%d", H);
  if (!opt(c, "height", num)) { api->config_destroy(c); return NULL; }
  if (!opt(c, "preset", "ultrafast")) { api->config_destroy(c); return NULL; }
  if (bitrate > 0) {
    snprintf(num, sizeof(num), "%d", bitrate);
    if (!opt(c, "bitrate", num)) { api->config_destroy(c); return NULL; }
    if (!opt(c, "rc-algorithm", "lambda")) { api->config_destroy(c); return NULL; }
  }
  if (roi_rc) {
    if (!opt(c, "roi-rc", "1")) { api->config_destroy(c); return NULL; }
  }
  return c;
}

/* ----------------------------- byte buffers ----------------------------- */

typedef struct {
  uint8_t *data;
  uint32_t len;
  uint32_t cap;
} roi_bytestream_t;

static void bs_append(roi_bytestream_t *bs, const uint8_t *d, uint32_t n)
{
  if (bs->len + n > bs->cap) {
    uint32_t cap = (bs->len + n) * 2 + 4096;
    uint8_t *nd = (uint8_t *)realloc(bs->data, cap);
    if (!nd) { fprintf(stderr, "out of memory\n"); exit(2); }
    bs->data = nd;
    bs->cap = cap;
  }
  memcpy(bs->data + bs->len, d, n);
  bs->len += n;
}

static void bs_free(roi_bytestream_t *bs)
{
  free(bs->data);
  bs->data = NULL;
  bs->len = bs->cap = 0;
}

/* --------------------------- output collection -------------------------- */

typedef struct {
  int poc;
  int slice_type;
  int qp;
  uint32_t bytes;
  kvz_picture *rec;
  kvz_picture *src;
} roi_out_frame_t;

typedef struct {
  roi_bytestream_t bs;
  roi_out_frame_t *frames;
  int nframes;
  int cap;
  kvz_encoder *enc;
} roi_run_t;

typedef void (*roi_make_fn)(kvz_picture *pic, int frame_index, int W, int H, void *ctx);

static void run_add_frame(roi_run_t *r, const kvz_frame_info *info, uint32_t len,
                          kvz_picture *rec, kvz_picture *src)
{
  if (r->nframes == r->cap) {
    r->cap = r->cap ? r->cap * 2 : 16;
    r->frames = (roi_out_frame_t *)realloc(r->frames, r->cap * sizeof(*r->frames));
  }
  roi_out_frame_t *f = &r->frames[r->nframes++];
  f->poc = info ? info->poc : -1;
  f->slice_type = info ? (int)info->slice_type : -1;
  f->qp = info ? info->qp : -1;
  f->bytes = len;
  f->rec = rec;
  f->src = src;
}

static int encode_collect(kvz_encoder *e, kvz_picture *in, roi_run_t *r)
{
  kvz_data_chunk *chunks = NULL;
  uint32_t len = 0;
  kvz_picture *rec = NULL, *src = NULL;
  kvz_frame_info info;
  memset(&info, 0, sizeof(info));

  if (!api->encoder_encode(e, in, &chunks, &len, &rec, &src, &info)) return 0;
  for (kvz_data_chunk *t = chunks; t; t = t->next) {
    bs_append(&r->bs, t->data, t->len);
  }
  if (len > 0) {
    run_add_frame(r, &info, len, rec, src);
  } else {
    api->picture_free(rec);
    api->picture_free(src);
  }
  api->chunk_free(chunks);
  return 1;
}

/**
 * \brief Encode nframes generated pictures and drain the pipeline.
 *
 * The encoder is left open in run->enc so the caller can inspect the ROI-RC
 * trace before closing it.  Collected reconstruction/source pictures are
 * owned by run and freed with roi_run_free.
 */
static int roi_run_encode(kvz_config *cfg, int W, int H, int nframes,
                          roi_make_fn make, void *ctx, roi_run_t *r)
{
  memset(r, 0, sizeof(*r));
  r->enc = api->encoder_open(cfg);
  if (!r->enc) return 0;

  for (int i = 0; i < nframes; ++i) {
    kvz_picture *in = api->picture_alloc(W, H);
    if (!in) return 0;
    in->pts = i;
    make(in, i, W, H, ctx);
    if (!encode_collect(r->enc, in, r)) {
      api->picture_free(in);
      return 0;
    }
    api->picture_free(in);
  }

  for (int drain = 0; drain < nframes + 24 && r->nframes < nframes; ++drain) {
    if (!encode_collect(r->enc, NULL, r)) return 0;
  }
  return r->nframes == nframes;
}

static void roi_run_free(roi_run_t *r)
{
  if (!r) return;
  for (int i = 0; i < r->nframes; ++i) {
    api->picture_free(r->frames[i].rec);
    api->picture_free(r->frames[i].src);
  }
  free(r->frames);
  bs_free(&r->bs);
}

static const roi_out_frame_t *run_find_poc(const roi_run_t *r, int poc)
{
  for (int i = 0; i < r->nframes; ++i) {
    if (r->frames[i].poc == poc) return &r->frames[i];
  }
  return NULL;
}

/* ------------------------------ geometry -------------------------------- */

static void ctu_areas(int W, int H, int cols, int rows, int *p)
{
  for (int gy = 0; gy < rows; ++gy) {
    for (int gx = 0; gx < cols; ++gx) {
      int pw = MIN(64, W - gx * 64);
      int ph = MIN(64, H - gy * 64);
      p[gx + gy * cols] = pw * ph;
    }
  }
}

static double ctu_region_mse(const kvz_picture *rec, const kvz_picture *src,
                             int W, int H, const int *indices, int nidx, int cols)
{
  double se = 0.0;
  long cnt = 0;
  for (int k = 0; k < nidx; ++k) {
    int idx = indices[k];
    int gx = idx % cols;
    int gy = idx / cols;
    int x0 = gx * 64, y0 = gy * 64;
    int x1 = MIN(x0 + 64, W);
    int y1 = MIN(y0 + 64, H);
    for (int y = y0; y < y1; ++y) {
      for (int x = x0; x < x1; ++x) {
        int d = (int)rec->y[y * rec->stride + x] -
                (int)src->y[y * src->stride + x];
        se += (double)d * d;
        ++cnt;
      }
    }
  }
  return cnt ? se / (double)cnt : 0.0;
}

/* ----------------- independent long-double reference solver -------------- */

static long double ref_F(long double c, const long double *a,
                          const long double *lo, const long double *hi, int n)
{
  long double F = 0.0L;
  for (int i = 0; i < n; ++i) {
    long double v = c * a[i];
    long double t = v < lo[i] ? lo[i] : (v > hi[i] ? hi[i] : v);
    F += t;
  }
  return F;
}

/**
 * \brief Independent oracle: same specification but long double and a plain
 * bracketed bisection, written separately from kvz_roi_rc_solve.
 */
static int ref_solve_ld(double B, const double *raw_b, const int *d,
                        const int *p, int n, long double *tout, long double *cout)
{
  long double P = 0.0L;
  for (int i = 0; i < n; ++i) {
    if (p[i] <= 0) return 0;
    P += (long double)p[i];
  }
  int positive = 0;
  for (int i = 0; i < n; ++i) {
    if (isfinite(raw_b[i]) && raw_b[i] > 0.0) positive = 1;
  }

  long double *b = (long double *)malloc((size_t)n * sizeof(long double));
  long double *a = (long double *)malloc((size_t)n * sizeof(long double));
  long double *lo = (long double *)malloc((size_t)n * sizeof(long double));
  long double *hi = (long double *)malloc((size_t)n * sizeof(long double));
  if (!b || !a || !lo || !hi) {
    free(b); free(a); free(lo); free(hi);
    return 0;
  }

  long double sumb = 0.0L;
  for (int i = 0; i < n; ++i) {
    long double af = (long double)p[i] / P;
    if (!positive) {
      b[i] = af;
    } else {
      long double bi = (isfinite(raw_b[i]) && raw_b[i] > 0.0) ?
                       (long double)raw_b[i] : 0.0L;
      long double floor_b = 1e-12L * af;
      b[i] = bi > floor_b ? bi : floor_b;
    }
    sumb += b[i];
  }
  for (int i = 0; i < n; ++i) b[i] /= sumb;

  long double Bd = (long double)B;
  for (int i = 0; i < n; ++i) {
    long double af = (long double)p[i] / P;
    a[i] = b[i] * powl(2.0L, -(long double)d[i] / 6.0L);
    lo[i] = Bd * af / 4.0L;
    hi[i] = 4.0L * Bd * af;
  }

  long double clo = 0.0L, chi = 1.0L;
  while (ref_F(chi, a, lo, hi, n) < Bd && chi < 1e290L) chi *= 2.0L;
  for (int it = 0; it < 220; ++it) {
    long double cmid = (clo + chi) * 0.5L;
    if (ref_F(cmid, a, lo, hi, n) < Bd) clo = cmid;
    else chi = cmid;
  }
  long double c = (clo + chi) * 0.5L;
  for (int i = 0; i < n; ++i) {
    long double v = c * a[i];
    tout[i] = v < lo[i] ? lo[i] : (v > hi[i] ? hi[i] : v);
  }
  if (cout) *cout = c;

  free(b); free(a); free(lo); free(hi);
  return 1;
}

static int check_solver_case(const char *label, double B,
                             const double *rb, const int *d, const int *p, int n)
{
  double *t = (double *)malloc((size_t)n * sizeof(double));
  long double *rt = (long double *)malloc((size_t)n * sizeof(long double));
  double c = -1.0;
  int ok = t && rt && kvz_roi_rc_solve(B, rb, d, p, n, t, &c);
  if (!ok) {
    fprintf(stderr, "allocation: solver rejected case %s\n", label);
    free(t); free(rt);
    return 0;
  }
  if (!ref_solve_ld(B, rb, d, p, n, rt, NULL)) {
    fprintf(stderr, "allocation: reference failed case %s\n", label);
    free(t); free(rt);
    return 0;
  }

  double P = 0.0;
  for (int i = 0; i < n; ++i) P += p[i];
  double sum = 0.0;
  for (int i = 0; i < n; ++i) sum += t[i];

  if (fabs(sum - B) > 1e-8 * B) {
    fprintf(stderr, "allocation %s: conservation failed sum=%.17g B=%.17g rel=%g\n",
            label, sum, B, fabs(sum - B) / B);
    free(t); free(rt);
    return 0;
  }
  for (int i = 0; i < n; ++i) {
    double af = (double)p[i] / P;
    double lo = B * af / 4.0;
    double hi = 4.0 * B * af;
    double rt_i = (double)rt[i];
    double scale = MAX(1.0, fabs(rt_i));
    if (t[i] < lo * (1.0 - 1e-12) - 1e-9 * B ||
        t[i] > hi * (1.0 + 1e-12) + 1e-9 * B) {
      fprintf(stderr, "allocation %s: t[%d]=%.17g outside [%.17g, %.17g]\n",
              label, i, t[i], lo, hi);
      free(t); free(rt);
      return 0;
    }
    if (fabs(t[i] - rt_i) > 1e-7 * scale) {
      fprintf(stderr, "allocation %s: t[%d]=%.17g vs ref %.17g\n",
              label, i, t[i], rt_i);
      free(t); free(rt);
      return 0;
    }
  }
  printf("  allocation case %-18s n=%2d sum_rel_err=%.2e OK\n",
         label, n, fabs(sum - B) / B);
  free(t); free(rt);
  return 1;
}

static int group_allocation(void)
{
  /* 192x136 -> 3x3 CTU grid with an 8-pixel bottom edge row. */
  int p192[ROI_TEST_NCTU];
  ctu_areas(ROI_TEST_W, ROI_TEST_H, ROI_TEST_COLS, ROI_TEST_ROWS, p192);
  CHECK(p192[0] == 4096);                 /* full top-left CTU */
  CHECK(p192[2] == 4096);                 /* top-right: width divisible by 64 */
  CHECK(p192[2 + 2 * ROI_TEST_COLS] == 64 * 8);  /* bottom-right edge */
  CHECK(p192[0 + 2 * ROI_TEST_COLS] == 64 * 8);  /* bottom-left edge */
  double P192 = 0.0;
  for (int i = 0; i < ROI_TEST_NCTU; ++i) P192 += p192[i];
  CHECK(P192 == (double)(ROI_TEST_W * ROI_TEST_H));

  /* 264x130 -> 5x3 CTU grid with 8-pixel right and 2-pixel bottom edges. */
  int p264[15];
  ctu_areas(264, 130, 5, 3, p264);
  CHECK(p264[4 + 2 * 5] == 8 * 2);        /* bottom-right corner */
  CHECK(p264[4 + 0 * 5] == 8 * 64);       /* right edge, top row */
  CHECK(p264[0 + 2 * 5] == 64 * 2);       /* bottom edge, left column */
  double P264 = 0.0;
  for (int i = 0; i < 15; ++i) P264 += p264[i];
  CHECK(P264 == 264.0 * 130.0);

  /* Basic uniform weights, all-zero ROI map on the 192x136 geometry. */
  {
    double rb[ROI_TEST_NCTU];
    int d[ROI_TEST_NCTU];
    for (int i = 0; i < ROI_TEST_NCTU; ++i) { rb[i] = 1.0 / ROI_TEST_NCTU; d[i] = 0; }
    CHECK(check_solver_case("zero_map_192x136", 7200.0, rb, d, p192, ROI_TEST_NCTU));
  }

  /* Same geometry with a varied offset map and a different budget. */
  {
    double rb[ROI_TEST_NCTU];
    int d[ROI_TEST_NCTU];
    for (int i = 0; i < ROI_TEST_NCTU; ++i) {
      rb[i] = 0.05 + 0.9 * ((i * 37 % 11) / 10.0);
      d[i] = (i * 7 % 13) - 6;
    }
    CHECK(check_solver_case("varied_192x136", 28800.0, rb, d, p192, ROI_TEST_NCTU));
  }

  /* 264x130 edge geometry with non-uniform weights/offsets. */
  {
    double rb[15];
    int d[15];
    for (int i = 0; i < 15; ++i) {
      rb[i] = (i % 3 == 0) ? 0.0 : (0.1 + 0.07 * (i % 5));
      d[i] = (i * 5 % 17) - 8;
    }
    CHECK(check_solver_case("edges_264x130", 12000.0, rb, d, p264, 15));
  }

  /* Explicit simultaneous lower- and upper-bound saturation.
   * n=6 equal areas, B=24000 -> lo=1000, hi=16000.
   * block 0: large positive offset -> tiny effective weight -> hits lo.
   * block 1: strong negative offset  -> huge effective weight -> hits hi.
   * blocks 2..5: neutral, solve linearly at t=1750 with c~17500. */
  {
    int p6[6] = { 4096, 4096, 4096, 4096, 4096, 4096 };
    double rb6[6] = { 0.5, 0.1, 0.1, 0.1, 0.1, 0.1 };
    int d6[6] = { 51, -51, 0, 0, 0, 0 };
    double t[6];
    double c = 0.0;
    CHECK(kvz_roi_rc_solve(24000.0, rb6, d6, p6, 6, t, &c));
    double sum = 0.0;
    for (int i = 0; i < 6; ++i) sum += t[i];
    CHECK(fabs(sum - 24000.0) <= 1e-8 * 24000.0);
    CHECK(fabs(t[0] - 1000.0) <= 1e-6 * 1000.0);   /* lower bound */
    CHECK(fabs(t[1] - 16000.0) <= 1e-6 * 16000.0); /* upper bound */
    for (int i = 2; i < 6; ++i) CHECK(fabs(t[i] - 1750.0) < 2.0);
    CHECK(c > 0.0);
    printf("  both-bounds saturation: t=[%.1f %.1f %.1f %.1f %.1f %.1f] c=%.3f OK\n",
           t[0], t[1], t[2], t[3], t[4], t[5], c);
  }

  /* Individual zero weights participate in the same solve.
   * n=4 equal areas, B=8000 -> lo=500, hi=8000. */
  {
    int p4[4] = { 4096, 4096, 4096, 4096 };
    double rb4[4] = { 1.0, 0.0, 0.0, 0.0 };
    int d4[4] = { 0, 0, 0, 0 };
    double t[4];
    CHECK(kvz_roi_rc_solve(8000.0, rb4, d4, p4, 4, t, NULL));
    double sum = t[0] + t[1] + t[2] + t[3];
    CHECK(fabs(sum - 8000.0) <= 1e-8 * 8000.0);
    for (int i = 1; i < 4; ++i) CHECK(fabs(t[i] - 500.0) <= 1e-6 * 500.0);
    CHECK(fabs(t[0] - 6500.0) < 1e-3);
    printf("  zero weights: t=[%.2f %.2f %.2f %.2f] OK\n", t[0], t[1], t[2], t[3]);
  }

  /* All-zero raw weights -> area proportions, still a valid solve. */
  {
    int p3[3] = { 4096, 4096, 512 };
    double rb3[3] = { 0.0, 0.0, 0.0 };
    int d3[3] = { 0, 0, 0 };
    CHECK(check_solver_case("all_zero_weights", 5000.0, rb3, d3, p3, 3));
  }

  /* Non-positive / non-finite B must fail without producing NaN. */
  {
    int p[2] = { 4096, 4096 };
    double rb[2] = { 0.5, 0.5 };
    int d[2] = { 0, 0 };
    double t[2] = { -1.0, -1.0 };
    CHECK(!kvz_roi_rc_solve(0.0, rb, d, p, 2, t, NULL));
    CHECK(!kvz_roi_rc_solve(-123.0, rb, d, p, 2, t, NULL));
    CHECK(!kvz_roi_rc_solve(NAN, rb, d, p, 2, t, NULL));
    CHECK(!kvz_roi_rc_solve(INFINITY, rb, d, p, 2, t, NULL));
    CHECK(!isnan(t[0]) && !isnan(t[1]));
    printf("  invalid B (0/negative/NaN/Inf) rejected cleanly OK\n");
  }

  /* Deterministic pseudo-random fuzz against the independent reference,
   * including zero weights and extreme offsets. */
  {
    unsigned seed = 0x1234567u;
    for (int tc = 0; tc < 60; ++tc) {
      seed = seed * 1103515245u + 12345u;
      int n = 1 + (int)(seed % 20);
      int *p = (int *)malloc((size_t)n * sizeof(int));
      double *rb = (double *)malloc((size_t)n * sizeof(double));
      int *d = (int *)malloc((size_t)n * sizeof(int));
      double B = (tc % 4 == 0) ? 1.0 : (tc % 4 == 1 ? 7200.0 :
                                        (tc % 4 == 2 ? 28800.0 : 100000.0));
      for (int i = 0; i < n; ++i) {
        seed = seed * 1103515245u + 12345u;
        p[i] = 64 + (int)(seed % 4033);            /* 64..4096 */
        seed = seed * 1103515245u + 12345u;
        rb[i] = (seed % 7 == 0) ? 0.0 : (double)(seed % 1000) / 1000.0;
        seed = seed * 1103515245u + 12345u;
        d[i] = (int)(seed % 103) - 51;             /* -51..51 */
      }
      char label[32];
      snprintf(label, sizeof(label), "fuzz_%d", tc);
      int ok = check_solver_case(label, B, rb, d, p, n);
      free(p); free(rb); free(d);
      CHECK(ok);
    }
  }

  printf("ROI_RC allocation group all checks passed\n");
  return 1;
}

/* ----------------------------- feedback --------------------------------- */

typedef struct {
  int roi_on;
} feedback_ctx_t;

static void feedback_make(kvz_picture *pic, int n, int W, int H, void *ctx_)
{
  feedback_ctx_t *ctx = (feedback_ctx_t *)ctx_;

  /* Static smooth background with a faint fixed checker: identical in every
   * frame and identical between the roi-on and control runs. */
  for (int y = 0; y < H; ++y) {
    for (int x = 0; x < W; ++x) {
      int v = 26 + (x * 42 / W) + (y * 26 / H) + (((x >> 3) ^ (y >> 3)) & 1) * 6;
      pic->y[y * pic->stride + x] = (kvz_pixel)CLIP(0, 255, v);
    }
  }
  for (int y = 0; y < H / 2; ++y) {
    for (int x = 0; x < W / 2; ++x) {
      pic->u[y * pic->stride / 2 + x] = (kvz_pixel)(128 + ((n & 1) ? 4 : -4));
      pic->v[y * pic->stride / 2 + x] = (kvz_pixel)128;
    }
  }

  /* A high-frequency 64x64 textured block moving along CTU-aligned positions
   * across the top two CTU rows (the "moving texture"). */
  static const int path[6][2] = {
    { 0, 0 }, { 1, 0 }, { 2, 0 }, { 2, 1 }, { 1, 1 }, { 0, 1 }
  };
  int pi = n % 6;
  int bx = path[pi][0] * 64;
  int by = path[pi][1] * 64;
  for (int dy = 0; dy < 64; ++dy) {
    int y = by + dy;
    if (y >= H) break;
    for (int dx = 0; dx < 64; ++dx) {
      int x = bx + dx;
      if (x >= W) break;
      int pat = (dx * 3 + dy * 5 + n * 17 + (dx * dy) % 11) & 63;
      pic->y[y * pic->stride + x] = (kvz_pixel)(40 + pat * 3);
    }
  }

  if (ctx->roi_on) {
    /* 3x3 map matching the CTU grid: the CTU carrying the moving block is
     * boosted with d=-12 (r=4), all others get d=+6 (r~0.707). */
    int8_t *roi = (int8_t *)calloc(ROI_TEST_NCTU, sizeof(int8_t));
    assert(roi != NULL);
    for (int i = 0; i < ROI_TEST_NCTU; ++i) roi[i] = 6;
    roi[path[pi][1] * ROI_TEST_COLS + path[pi][0]] = -12;
    pic->roi.width = ROI_TEST_COLS;
    pic->roi.height = ROI_TEST_ROWS;
    pic->roi.roi_array = roi;
  }
}

/* Exact copy of the library's static update_parameters math for the training
 * feedback cross-check. */
static double ref_clip_lambda(double lambda)
{
  if (isnan(lambda)) return 10000.0;
  return CLIP(0.1, 10000.0, lambda);
}

static void ref_update_parameters(uint32_t bits, uint32_t pixels,
                                  double lambda_real, double *alpha, double *beta)
{
  double bpp = (double)bits / (double)pixels;
  double lambda_comp = ref_clip_lambda(*alpha * pow(bpp, *beta));
  double lambda_log_ratio = log(lambda_real) - log(lambda_comp);
  *alpha += 0.10 * lambda_log_ratio * (*alpha);
  *alpha = CLIP(0.05, 20.0, *alpha);
  *beta += 0.05 * lambda_log_ratio * CLIP(-5.0, -1.0, log(bpp));
  *beta = CLIP(-3.0, -0.1, *beta);
}

static int group_feedback(void)
{
  enum { NFRAMES = 18 };

  /* Main run: roi-rc on, gop 8 with an 8-frame intra period so the sequence
   * spans at least two GOPs / IDR cycles. */
  kvz_config *cfg = new_rc_config(ROI_TEST_W, ROI_TEST_H, 180000, 1);
  CHECK(cfg);
  CHECK(opt(cfg, "threads", "1"));
  CHECK(opt(cfg, "owf", "0"));
  CHECK(opt(cfg, "wpp", "0"));
  CHECK(opt(cfg, "gop", "8"));
  CHECK(opt(cfg, "period", "8"));

  feedback_ctx_t ctx_on = { 1 };
  roi_run_t run_on;
  CHECK(roi_run_encode(cfg, ROI_TEST_W, ROI_TEST_H, NFRAMES, feedback_make, &ctx_on, &run_on));
  CHECK(run_on.enc);

  int nrec = kvz_roi_rc_trace_count(run_on.enc);
  CHECK(nrec == NFRAMES);

  for (int k = 0; k < nrec; ++k) {
    const kvz_roi_rc_frame_record *rec = kvz_roi_rc_trace_record(run_on.enc, k);
    CHECK(rec);
    CHECK(rec->active);
    CHECK(rec->num_ctus == ROI_TEST_NCTU);
    CHECK(rec->ctu_columns == ROI_TEST_COLS);
    CHECK(rec->ctu_rows == ROI_TEST_ROWS);
    CHECK(rec->map_nonzero);
    double sum = 0.0;
    uint64_t real_bits_total = 0;
    for (int i = 0; i < rec->num_ctus; ++i) {
      double t = rec->roi_target_bits[i];
      CHECK(isfinite(t) && t > 0.0);
      sum += t;
      /* Capture must carry the same planned budget and the real CABAC
       * per-CTU measurement (the same write-point value the original RC
       * trainer consumes; a few edge CTUs may legitimately report a zero
       * window delta, so only the frame total is asserted here). */
      CHECK(rec->ctu[i].target_bits == t);
      CHECK(rec->ctu[i].pixels > 0.0);
      real_bits_total += rec->ctu[i].bits;
    }
    CHECK(fabs(sum - rec->B) <= 1e-8 * rec->B);
    CHECK(real_bits_total > 0);
    /* The real CTU bits must stay in the same order of magnitude as the
     * returned frame bitstream (which additionally contains NAL/slice
     * headers); the planned budget is never substituted for actual bits. */
    const roi_out_frame_t *fo = run_find_poc(&run_on, rec->poc);
    if (fo) {
      CHECK(real_bits_total <= (uint64_t)fo->bytes * 8 + 2048);
    }
  }
  printf("  feedback: %d frame budgets conserved (rel err <= 1e-8); real CABAC "
         "bits collected per frame OK\n", nrec);

  /* Check 1: the planned budget enters the alpha/beta model and produces the
   * recorded lambda.  Record 0 uses the initial frame model parameters for
   * every CTU, so the relation is exact and the ROI spread is visible. */
  {
    const kvz_roi_rc_frame_record *r0 = kvz_roi_rc_trace_record(run_on.enc, 0);
    CHECK(r0 && r0->active);
    int face_idx = -1;
    int face_qp = 999, bg_same_area_min_qp = 999;
    double face_pixels = 0.0;
    for (int i = 0; i < r0->num_ctus; ++i) {
      const kvz_roi_rc_ctu_obs *o = &r0->ctu[i];
      double expected_lambda = ref_clip_lambda(
          o->rc_alpha * pow(o->target_bits / o->pixels, o->rc_beta));
      CHECK(fabs(o->lambda - expected_lambda) <= 1e-8 * MAX(1.0, expected_lambda));
      int qp = o->qp;
      if (r0->roi_d[i] < 0) {
        face_idx = i;
        face_qp = MIN(face_qp, qp);
        face_pixels = o->pixels;
      }
    }
    CHECK(face_idx >= 0);
    /* Compare against background CTUs of the SAME effective area: edge CTUs
     * have a much smaller p_i, so t_i/p_i raises their bpp (and lowers QP)
     * by the specified model conversion regardless of the ROI offset. */
    for (int i = 0; i < r0->num_ctus; ++i) {
      const kvz_roi_rc_ctu_obs *o = &r0->ctu[i];
      if (i == face_idx || r0->roi_d[i] < 0) continue;  /* background offsets */
      if (fabs(o->pixels - face_pixels) < 1.0) {
        bg_same_area_min_qp = MIN(bg_same_area_min_qp, o->qp);
      }
    }
    CHECK(bg_same_area_min_qp < 999);
    CHECK(face_qp <= bg_same_area_min_qp - 3);
    printf("  feedback frame0 model: boosted same-area CTU qp=%d vs background "
           "min qp=%d OK\n", face_qp, bg_same_area_min_qp);
  }

  /* Check 2: real CABAC bits and the actual final lambda feed the next
   * frame's per-CTU alpha/beta training, replicated independently here. */
  {
    int trained = 0;
    for (int k = 1; k < nrec; ++k) {
      const kvz_roi_rc_frame_record *prev = kvz_roi_rc_trace_record(run_on.enc, k - 1);
      const kvz_roi_rc_frame_record *cur = kvz_roi_rc_trace_record(run_on.enc, k);
      CHECK(prev && cur);
      for (int i = 0; i < cur->num_ctus; ++i) {
        double alpha = prev->ctu[i].rc_alpha;
        double beta = prev->ctu[i].rc_beta;
        double actual_lambda = prev->ctu[i].adjust_lambda > 0.0 ?
                               prev->ctu[i].adjust_lambda : prev->ctu[i].lambda;
        ref_update_parameters(prev->ctu[i].bits, (uint32_t)prev->ctu[i].pixels,
                             actual_lambda, &alpha, &beta);
        CHECK(fabs(alpha - cur->ctu[i].rc_alpha) <= 1e-8 * MAX(1.0, alpha));
        CHECK(fabs(beta - cur->ctu[i].rc_beta) <= 1e-9);
        if (fabs(cur->ctu[i].rc_alpha - 3.2003) > 1e-6 ||
            fabs(cur->ctu[i].rc_beta + 1.367) > 1e-6) {
          trained = 1;
        }
      }
    }
    CHECK(trained);
    printf("  feedback: %d consecutive frame pairs reproduce alpha/beta training "
           "from real bits/lambda OK\n", nrec - 1);
  }

  /* Check 3: final quantization lands in the reconstruction.  Compare the
   * boosted region of the first IDR against a roi-rc-off / no-ROI control
   * encode of the identical sequence, pairing outputs by POC. */
  {
    kvz_config *cfg0 = new_rc_config(ROI_TEST_W, ROI_TEST_H, 180000, 0);
    CHECK(cfg0);
    CHECK(opt(cfg0, "threads", "1"));
    CHECK(opt(cfg0, "owf", "0"));
    CHECK(opt(cfg0, "wpp", "0"));
    CHECK(opt(cfg0, "gop", "8"));
    CHECK(opt(cfg0, "period", "8"));
    feedback_ctx_t ctx_off = { 0 };
    roi_run_t run_off;
    CHECK(roi_run_encode(cfg0, ROI_TEST_W, ROI_TEST_H, NFRAMES, feedback_make, &ctx_off, &run_off));

    int found_idr = 0;
    for (int fi = 0; fi < run_on.nframes && !found_idr; ++fi) {
      const roi_out_frame_t *fo = &run_on.frames[fi];
      if (fo->slice_type != KVZ_SLICE_I) continue;
      const kvz_roi_rc_frame_record *rec = NULL;
      for (int k = 0; k < nrec; ++k) {
        const kvz_roi_rc_frame_record *r = kvz_roi_rc_trace_record(run_on.enc, k);
        if (r && r->poc == fo->poc) { rec = r; break; }
      }
      CHECK(rec);
      int boosted[ROI_TEST_NCTU];
      int nb = 0;
      for (int i = 0; i < rec->num_ctus; ++i) {
        if (rec->roi_d[i] < 0) boosted[nb++] = i;
      }
      CHECK(nb > 0);
      const roi_out_frame_t *fc = run_find_poc(&run_off, fo->poc);
      CHECK(fc && fc->rec && fc->src);
      double mse_on = ctu_region_mse(fo->rec, fo->src, ROI_TEST_W, ROI_TEST_H,
                                     boosted, nb, ROI_TEST_COLS);
      double mse_off = ctu_region_mse(fc->rec, fc->src, ROI_TEST_W, ROI_TEST_H,
                                      boosted, nb, ROI_TEST_COLS);
      printf("  feedback IDR poc=%d boosted-region MSE roi-rc=%.2f vs control=%.2f\n",
             fo->poc, mse_on, mse_off);
      CHECK(mse_on < 0.75 * mse_off);
      found_idr = 1;
    }
    CHECK(found_idr);

    roi_run_free(&run_off);
    api->encoder_close(run_off.enc);
    api->config_destroy(cfg0);

    roi_run_free(&run_on);
    api->encoder_close(run_on.enc);
    api->config_destroy(cfg);
  }

  /* Check 4: with VAQ enabled the adjusted actual lambda is what trains the
   * next frame and the adjustment is observable. */
  {
    kvz_config *cv = new_rc_config(ROI_TEST_W, ROI_TEST_H, 180000, 1);
    CHECK(cv);
    CHECK(opt(cv, "threads", "1"));
    CHECK(opt(cv, "owf", "0"));
    CHECK(opt(cv, "wpp", "0"));
    CHECK(opt(cv, "gop", "0"));
    CHECK(opt(cv, "vaq", "5"));
    feedback_ctx_t ctx_v = { 1 };
    roi_run_t run_v;
    CHECK(roi_run_encode(cv, ROI_TEST_W, ROI_TEST_H, 8, feedback_make, &ctx_v, &run_v));
    int nv = kvz_roi_rc_trace_count(run_v.enc);
    CHECK(nv == 8);
    int vaq_changed = 0;
    for (int k = 0; k < nv; ++k) {
      const kvz_roi_rc_frame_record *r = kvz_roi_rc_trace_record(run_v.enc, k);
      CHECK(r && r->active);
      for (int i = 0; i < r->num_ctus; ++i) {
        if (r->ctu[i].adjust_lambda > 0.0 &&
            (r->ctu[i].adjust_qp != r->ctu[i].qp ||
             fabs(r->ctu[i].adjust_lambda - r->ctu[i].lambda) > 1e-9)) {
          vaq_changed = 1;
        }
      }
    }
    CHECK(vaq_changed);
    /* Chain training using the post-VAQ lambda. */
    for (int k = 1; k < nv; ++k) {
      const kvz_roi_rc_frame_record *prev = kvz_roi_rc_trace_record(run_v.enc, k - 1);
      const kvz_roi_rc_frame_record *cur = kvz_roi_rc_trace_record(run_v.enc, k);
      for (int i = 0; i < cur->num_ctus; ++i) {
        double alpha = prev->ctu[i].rc_alpha;
        double beta = prev->ctu[i].rc_beta;
        double actual = prev->ctu[i].adjust_lambda > 0.0 ?
                        prev->ctu[i].adjust_lambda : prev->ctu[i].lambda;
        ref_update_parameters(prev->ctu[i].bits, (uint32_t)prev->ctu[i].pixels,
                             actual, &alpha, &beta);
        CHECK(fabs(alpha - cur->ctu[i].rc_alpha) <= 1e-8 * MAX(1.0, alpha));
        CHECK(fabs(beta - cur->ctu[i].rc_beta) <= 1e-9);
      }
    }
    printf("  feedback VAQ: adjusted lambdas observed and used in training OK\n");
    roi_run_free(&run_v);
    api->encoder_close(run_v.enc);
    api->config_destroy(cv);
  }

  printf("ROI_RC feedback group all checks passed\n");
  return 1;
}

/* ------------------------------- mapping -------------------------------- */

typedef struct {
  int nframes;
} mapping_ctx_t;

static void mapping_make(kvz_picture *pic, int n, int W, int H, void *ctx_)
{
  (void)ctx_;
  /* Deterministic moving-ish content (geometry mapping is what matters). */
  for (int y = 0; y < H; ++y) {
    for (int x = 0; x < W; ++x) {
      int v = (x * 17 + y * 29 + n * 13 + ((x ^ y) & 31)) & 255;
      pic->y[y * pic->stride + x] = (kvz_pixel)v;
    }
  }
  for (int y = 0; y < H / 2; ++y) {
    for (int x = 0; x < W / 2; ++x) {
      pic->u[y * pic->stride / 2 + x] = (kvz_pixel)(90 + ((x + n) & 63));
      pic->v[y * pic->stride / 2 + x] = (kvz_pixel)(150 - ((y + n) & 63));
    }
  }

  /* Non-uniform ROI grid 5x4, offsets change every frame. */
  const int rw = 5, rh = 4;
  int8_t *roi = (int8_t *)calloc((size_t)rw * rh, sizeof(int8_t));
  assert(roi != NULL);
  for (int y = 0; y < rh; ++y) {
    for (int x = 0; x < rw; ++x) {
      roi[x + y * rw] = (int8_t)(((x * 3 + y * 5 + n * 7) % 13) - 6);
    }
  }
  pic->roi.width = rw;
  pic->roi.height = rh;
  pic->roi.roi_array = roi;
}

static int mapping_expected_d_gen(int frame_n, int gx, int gy, int rw, int rh,
                                  int ccols, int crows)
{
  int rx = (int)((int64_t)gx * rw / ccols);
  int ry = (int)((int64_t)gy * rh / crows);
  if (rx >= rw) rx = rw - 1;
  if (ry >= rh) ry = rh - 1;
  return ((rx * 3 + ry * 5 + frame_n * 7) % 13) - 6;
}

static int mapping_expected_d(int frame_n, int gx, int gy, int rw, int rh)
{
  return mapping_expected_d_gen(frame_n, gx, gy, rw, rh,
                                ROI_TEST_COLS, ROI_TEST_ROWS);
}

static int mapping_run_config(const char *label, int threads, int owf, int wpp,
                              int tiles_split)
{
  enum { NFRAMES = 12 };
  kvz_config *cfg = new_rc_config(ROI_TEST_W, ROI_TEST_H, 180000, 1);
  CHECK(cfg);
  char num[32];
  snprintf(num, sizeof(num), "%d", threads);
  CHECK(opt(cfg, "threads", num));
  snprintf(num, sizeof(num), "%d", owf);
  CHECK(opt(cfg, "owf", num));
  snprintf(num, sizeof(num), "%d", wpp);
  CHECK(opt(cfg, "wpp", num));
  CHECK(opt(cfg, "gop", "0"));
  if (tiles_split) {
    /* Non-uniform tile splits at CTU boundaries: 128px -> 2 columns
     * (2 CTUs + 1 CTU), 64px -> 2 rows (1 CTU + 2 CTUs of geometry). */
    CHECK(opt(cfg, "tiles-width-split", "128"));
    CHECK(opt(cfg, "tiles-height-split", "64"));
    if (wpp) CHECK(opt(cfg, "wpp", "1"));  /* re-enable after tiles disabled it */
  }

  mapping_ctx_t ctx = { NFRAMES };
  roi_run_t run;
  CHECK(roi_run_encode(cfg, ROI_TEST_W, ROI_TEST_H, NFRAMES, mapping_make, &ctx, &run));
  CHECK(run.bs.len > 100);

  int nrec = kvz_roi_rc_trace_count(run.enc);
  CHECK(nrec == NFRAMES);

  int map_checksum_prev = 0;
  int frames_differ = 0;
  for (int k = 0; k < nrec; ++k) {
    const kvz_roi_rc_frame_record *rec = kvz_roi_rc_trace_record(run.enc, k);
    CHECK(rec);
    CHECK(rec->active);
    CHECK(rec->num_ctus == ROI_TEST_NCTU);
    CHECK(rec->ctu_columns == ROI_TEST_COLS);
    CHECK(rec->ctu_rows == ROI_TEST_ROWS);
    CHECK(rec->roi_width == 5);
    CHECK(rec->roi_height == 4);

    double sum = 0.0;
    int map_sum = 0;
    for (int gy = 0; gy < ROI_TEST_ROWS; ++gy) {
      for (int gx = 0; gx < ROI_TEST_COLS; ++gx) {
        int i = gx + gy * ROI_TEST_COLS;
        int expected = mapping_expected_d(k, gx, gy, 5, 4);
        CHECK(rec->roi_d[i] == expected);
        double t = rec->roi_target_bits[i];
        CHECK(isfinite(t) && t > 0.0);
        sum += t;
        map_sum += rec->roi_d[i] * (i + 1);
      }
    }
    CHECK(fabs(sum - rec->B) <= 1e-8 * rec->B);

    /* Record 0 uses the initial frame model for every CTU, so its recorded
     * lambda must equal the model evaluated with THIS global CTU's budget:
     * proves the worker indexed the same global block under tiles/WPP. */
    if (k == 0) {
      for (int i = 0; i < rec->num_ctus; ++i) {
        const kvz_roi_rc_ctu_obs *o = &rec->ctu[i];
        double expected_lambda = ref_clip_lambda(
            o->rc_alpha * pow(o->target_bits / o->pixels, o->rc_beta));
        CHECK(fabs(o->lambda - expected_lambda) <= 1e-8 * MAX(1.0, expected_lambda));
        CHECK(o->qp >= 0 && o->qp <= 51);
      }
    }
    if (k > 0 && map_sum != map_checksum_prev) frames_differ = 1;
    map_checksum_prev = map_sum;
  }
  CHECK(frames_differ);
  printf("  mapping config %-14s: %d frames x %d CTUs, one complete budget each, "
         "global mapping OK (bytes=%u)\n", label, nrec, ROI_TEST_NCTU, run.bs.len);

  roi_run_free(&run);
  api->encoder_close(run.enc);
  api->config_destroy(cfg);
  return 1;
}

static int group_mapping(void)
{
  CHECK(mapping_run_config("serial", 1, 0, 0, 0));
  CHECK(mapping_run_config("wpp+owf", 2, 1, 1, 0));
  CHECK(mapping_run_config("tiles+owf", 2, 1, 0, 1));
  CHECK(mapping_run_config("tiles+wpp+owf", 2, 2, 1, 1));
  printf("ROI_RC mapping group all checks passed\n");
  return 1;
}

/* ---------------------------- compatibility ----------------------------- */

static void compat_static_make(kvz_picture *pic, int n, int W, int H, void *ctx_)
{
  int zero_roi = ctx_ ? *(int *)ctx_ : 0;
  for (int y = 0; y < H; ++y) {
    for (int x = 0; x < W; ++x) {
      pic->y[y * pic->stride + x] = (kvz_pixel)(16 + ((x * 13 + y * 7 + n * 19 + (x * y % 59)) % 220));
    }
  }
  for (int y = 0; y < H / 2; ++y) {
    for (int x = 0; x < W / 2; ++x) {
      pic->u[y * pic->stride / 2 + x] = (kvz_pixel)(96 + (n % 16));
      pic->v[y * pic->stride / 2 + x] = (kvz_pixel)144;
    }
  }
  if (zero_roi) {
    int8_t *roi = (int8_t *)calloc(ROI_TEST_NCTU, sizeof(int8_t));
    assert(roi != NULL);
    pic->roi.width = ROI_TEST_COLS;
    pic->roi.height = ROI_TEST_ROWS;
    pic->roi.roi_array = roi;  /* all offsets zero */
  }
}

static int encode_simple_sequence(kvz_config *cfg, int nframes, int zero_roi,
                                 roi_run_t *run)
{
  return roi_run_encode(cfg, ROI_TEST_W, ROI_TEST_H, nframes,
                         compat_static_make, &zero_roi, run);
}

static int group_compatibility(void)
{
  /* --- config plumbing and defaults --- */
  {
    kvz_config *c = api->config_alloc();
    CHECK(c && api->config_init(c));
    CHECK(c->roi_rc == 0);
    CHECK(opt(c, "roi-rc", "1"));
    CHECK(c->roi_rc == 1);
    CHECK(opt(c, "roi-rc", "0"));
    CHECK(c->roi_rc == 0);
    CHECK(opt(c, "roi-rc", "true"));
    CHECK(c->roi_rc == 1);
    CHECK(opt(c, "no-roi-rc", NULL));
    CHECK(c->roi_rc == 0);
    CHECK(opt(c, "roi-rc", NULL));
    CHECK(c->roi_rc == 1);
    api->config_destroy(c);
    printf("  config_parse roi-rc / no-roi-rc plumbing OK\n");
  }

  /* --- illegal combinations must fail encoder_open with a message --- */
  {
    kvz_config *c = api->config_alloc();
    CHECK(c && api->config_init(c));
    char num[32];
    snprintf(num, sizeof(num), "%d", ROI_TEST_W);
    CHECK(opt(c, "width", num));
    snprintf(num, sizeof(num), "%d", ROI_TEST_H);
    CHECK(opt(c, "height", num));
    CHECK(opt(c, "roi-rc", "1"));            /* no bitrate, default no-rc */
    kvz_encoder *e = api->encoder_open(c);
    CHECK(e == NULL);
    api->config_destroy(c);
    printf("  roi-rc without bitrate/rc rejected at encoder_open OK\n");
  }
  {
    kvz_config *c = new_rc_config(ROI_TEST_W, ROI_TEST_H, 180000, 1);
    CHECK(c);
    CHECK(opt(c, "rc-algorithm", "oba"));    /* OBA must stay on its path */
    kvz_encoder *e = api->encoder_open(c);
    CHECK(e == NULL);
    api->config_destroy(c);
    printf("  roi-rc with rc-algorithm=oba rejected at encoder_open OK\n");
  }
  {
    kvz_config *c = api->config_alloc();
    CHECK(c && api->config_init(c));
    char num[32];
    snprintf(num, sizeof(num), "%d", ROI_TEST_W);
    CHECK(opt(c, "width", num));
    snprintf(num, sizeof(num), "%d", ROI_TEST_H);
    CHECK(opt(c, "height", num));
    CHECK(opt(c, "bitrate", "0"));
    CHECK(opt(c, "rc-algorithm", "lambda"));
    CHECK(opt(c, "roi-rc", "1"));
    kvz_encoder *e = api->encoder_open(c);
    CHECK(e == NULL);
    api->config_destroy(c);
    printf("  roi-rc with bitrate=0 rejected at encoder_open OK\n");
  }
  /* The valid combination opens. */
  {
    kvz_config *c = new_rc_config(ROI_TEST_W, ROI_TEST_H, 180000, 1);
    CHECK(c);
    kvz_encoder *e = api->encoder_open(c);
    CHECK(e != NULL);
    api->encoder_close(e);
    api->config_destroy(c);
    printf("  roi-rc + positive bitrate + lambda opens OK\n");
  }

  /* --- original fixed QP path still works with the switch off --- */
  {
    kvz_config *c = api->config_alloc();
    CHECK(c && api->config_init(c));
    char num[32];
    snprintf(num, sizeof(num), "%d", ROI_TEST_W);
    CHECK(opt(c, "width", num));
    snprintf(num, sizeof(num), "%d", ROI_TEST_H);
    CHECK(opt(c, "height", num));
    CHECK(opt(c, "preset", "ultrafast"));
    CHECK(opt(c, "threads", "1"));
    CHECK(opt(c, "owf", "0"));
    CHECK(opt(c, "wpp", "0"));
    CHECK(opt(c, "gop", "0"));
    CHECK(opt(c, "qp", "28"));
    roi_run_t run;
    int zero_roi = 0;
    CHECK(encode_simple_sequence(c, 6, zero_roi, &run));
    CHECK(run.bs.len > 100);
    printf("  legacy fixed-QP encode OK (bytes=%u)\n", run.bs.len);
    roi_run_free(&run);
    api->encoder_close(run.enc);
    api->config_destroy(c);
  }

  /* --- legacy picture.roi delta-QP usage with the switch off --- */
  {
    kvz_config *c_roi = new_rc_config(ROI_TEST_W, ROI_TEST_H, 180000, 0);
    kvz_config *c_plain = new_rc_config(ROI_TEST_W, ROI_TEST_H, 180000, 0);
    CHECK(c_roi && c_plain);
    for (int ci = 0; ci < 2; ++ci) {
      kvz_config *c = ci == 0 ? c_roi : c_plain;
      CHECK(opt(c, "threads", "1"));
      CHECK(opt(c, "owf", "0"));
      CHECK(opt(c, "wpp", "0"));
      CHECK(opt(c, "gop", "0"));
    }
    roi_run_t run_roi, run_noroi;
    CHECK(roi_run_encode(c_roi, ROI_TEST_W, ROI_TEST_H, 6, feedback_make,
                         &(feedback_ctx_t){ 1 }, &run_roi));
    int zero_roi = 0;
    CHECK(encode_simple_sequence(c_plain, 6, zero_roi, &run_noroi));
    CHECK(run_roi.bs.len > 100 && run_noroi.bs.len > 100);
    CHECK(run_roi.bs.len != run_noroi.bs.len ||
          memcmp(run_roi.bs.data, run_noroi.bs.data, run_roi.bs.len) != 0);
    /* The legacy ROI branch must have produced valid per-CTU QP state. */
    {
      double lam = 0; int qp = -1;
      CHECK(kvz_roi_rc_test_ctu_stats(run_roi.enc, 4, NULL, &lam, NULL, &qp,
                                      NULL, NULL, NULL, NULL, NULL));
      CHECK(qp >= 0 && qp <= 51);
    }
    printf("  legacy picture.roi delta-QP usage produces a distinct stream OK "
           "(roi bytes=%u, plain bytes=%u)\n", run_roi.bs.len, run_noroi.bs.len);
    roi_run_free(&run_roi);
    roi_run_free(&run_noroi);
    api->encoder_close(run_roi.enc);
    api->encoder_close(run_noroi.enc);
    api->config_destroy(c_roi);
    api->config_destroy(c_plain);
  }

  /* --- legacy ROI FILE input with the switch off --- */
  {
    const char *tmpdir = getenv("TMPDIR");
    char dir[512];
    if (tmpdir && tmpdir[0]) {
      size_t L = strlen(tmpdir);
      if (L > 0 && tmpdir[L - 1] == '/') snprintf(dir, sizeof(dir), "%s", tmpdir);
      else snprintf(dir, sizeof(dir), "%s/", tmpdir);
    } else {
      snprintf(dir, sizeof(dir), "/tmp/");
    }
    char path[600];
    snprintf(path, sizeof(path), "%sroi_rc_compat_roi.txt", dir);
    FILE *f = fopen(path, "w");
    CHECK(f);
    fprintf(f, "3 3\n-6 -6 0\n0 0 0\n0 0 0\n");
    CHECK(!fclose(f));
    kvz_config *c = new_rc_config(ROI_TEST_W, ROI_TEST_H, 180000, 0);
    CHECK(c);
    CHECK(opt(c, "threads", "1"));
    CHECK(opt(c, "owf", "0"));
    CHECK(opt(c, "wpp", "0"));
    CHECK(opt(c, "gop", "0"));
    CHECK(opt(c, "roi", path));
    roi_run_t run;
    int zero_roi = 0;
    CHECK(encode_simple_sequence(c, 6, zero_roi, &run));
    CHECK(run.bs.len > 100);
    printf("  legacy ROI file input (%s) encode OK (bytes=%u)\n", path, run.bs.len);
    roi_run_free(&run);
    api->encoder_close(run.enc);
    api->config_destroy(c);
    remove(path);

    /* The same ROI file input also feeds the new roi-rc budget path. */
    {
      const char *tmpdir2 = getenv("TMPDIR");
      char dir2[512];
      if (tmpdir2 && tmpdir2[0]) {
        size_t L2 = strlen(tmpdir2);
        if (L2 > 0 && tmpdir2[L2 - 1] == '/') snprintf(dir2, sizeof(dir2), "%s", tmpdir2);
        else snprintf(dir2, sizeof(dir2), "%s/", tmpdir2);
      } else {
        snprintf(dir2, sizeof(dir2), "/tmp/");
      }
      char path2[600];
      snprintf(path2, sizeof(path2), "%sroi_rc_compat_roi2.txt", dir2);
      FILE *f2 = fopen(path2, "w");
      CHECK(f2);
      fprintf(f2, "3 3\n-12 -12 6\n6 -12 6\n6 6 6\n");
      CHECK(!fclose(f2));

      kvz_config *c2 = new_rc_config(ROI_TEST_W, ROI_TEST_H, 180000, 1);
      CHECK(c2);
      CHECK(opt(c2, "threads", "1"));
      CHECK(opt(c2, "owf", "0"));
      CHECK(opt(c2, "wpp", "0"));
      CHECK(opt(c2, "gop", "0"));
      CHECK(opt(c2, "roi", path2));
      roi_run_t run2;
      CHECK(encode_simple_sequence(c2, 6, zero_roi, &run2));
      CHECK(run2.bs.len > 100);
      int nrec = kvz_roi_rc_trace_count(run2.enc);
      CHECK(nrec == 6);
      for (int k = 0; k < nrec; ++k) {
        const kvz_roi_rc_frame_record *rec = kvz_roi_rc_trace_record(run2.enc, k);
        CHECK(rec && rec->active && rec->map_present && rec->map_nonzero);
        double sum = 0.0;
        for (int i = 0; i < rec->num_ctus; ++i) sum += rec->roi_target_bits[i];
        CHECK(fabs(sum - rec->B) <= 1e-8 * rec->B);
        /* The file's -12 cells map to CTU indices 0,1,4 in the 3x3 grid. */
        CHECK(rec->roi_d[0] == -12);
        CHECK(rec->roi_d[1] == -12);
        CHECK(rec->roi_d[4] == -12);
      }
      printf("  ROI file + roi-rc budget path OK (%d frames, bytes=%u)\n",
             nrec, run2.bs.len);
      roi_run_free(&run2);
      api->encoder_close(run2.enc);
      api->config_destroy(c2);
      remove(path2);
    }
  }

  /* --- deterministic streams with the new switch off --- */
  {
    kvz_config *c1 = new_rc_config(ROI_TEST_W, ROI_TEST_H, 180000, 0);
    kvz_config *c2 = new_rc_config(ROI_TEST_W, ROI_TEST_H, 180000, 0);
    CHECK(c1 && c2);
    for (int i = 0; i < 2; ++i) {
      kvz_config *c = i == 0 ? c1 : c2;
      CHECK(opt(c, "threads", "1"));
      CHECK(opt(c, "owf", "0"));
      CHECK(opt(c, "wpp", "0"));
      CHECK(opt(c, "gop", "0"));
    }
    /* Exercise the --no-roi-rc spelling on the second config. */
    CHECK(opt(c2, "no-roi-rc", NULL));
    CHECK(c2->roi_rc == 0);
    roi_run_t r1, r2;
    int z = 0;
    CHECK(encode_simple_sequence(c1, 8, z, &r1));
    CHECK(encode_simple_sequence(c2, 8, z, &r2));
    CHECK(r1.bs.len == r2.bs.len);
    CHECK(memcmp(r1.bs.data, r2.bs.data, r1.bs.len) == 0);
    printf("  deterministic default-off streams identical (%u bytes) OK\n", r1.bs.len);
    roi_run_free(&r1); roi_run_free(&r2);
    api->encoder_close(r1.enc); api->encoder_close(r2.enc);
    api->config_destroy(c1); api->config_destroy(c2);
  }

  /* --- all-zero ROI map + roi-rc on must match no-ROI + switch off,
   *     including CTU target/QP/lambda (VAQ off, single thread) --- */
  {
    kvz_config *c_off = new_rc_config(ROI_TEST_W, ROI_TEST_H, 180000, 0);
    kvz_config *c_on  = new_rc_config(ROI_TEST_W, ROI_TEST_H, 180000, 1);
    CHECK(c_off && c_on);
    for (int i = 0; i < 2; ++i) {
      kvz_config *c = i == 0 ? c_off : c_on;
      CHECK(opt(c, "threads", "1"));
      CHECK(opt(c, "owf", "0"));
      CHECK(opt(c, "wpp", "0"));
      CHECK(opt(c, "gop", "0"));
    }
    roi_run_t r_off, r_on;
    int z0 = 0, z1 = 1;
    CHECK(encode_simple_sequence(c_off, 8, z0, &r_off));
    CHECK(encode_simple_sequence(c_on, 8, z1, &r_on));
    CHECK(r_off.bs.len == r_on.bs.len);
    CHECK(memcmp(r_off.bs.data, r_on.bs.data, r_off.bs.len) == 0);

    int nrec = kvz_roi_rc_trace_count(r_on.enc);
    CHECK(nrec == 8);
    const kvz_roi_rc_frame_record *last = kvz_roi_rc_trace_record(r_on.enc, nrec - 1);
    CHECK(last && last->active == 0);  /* all-zero map -> original RC path */
    for (int i = 0; i < ROI_TEST_NCTU; ++i) {
      double w_off, lam_off, adj_off, alpha_off, beta_off, pix_off;
      int qp_off, adjqp_off;
      uint32_t bits_off;
      CHECK(kvz_roi_rc_test_ctu_stats(r_off.enc, i, &w_off, &lam_off, &adj_off,
                                      &qp_off, &adjqp_off, &bits_off,
                                      &alpha_off, &beta_off, &pix_off));
      const kvz_roi_rc_ctu_obs *o = &last->ctu[i];
      CHECK(fabs(o->lambda - lam_off) <= 1e-12 * MAX(1.0, fabs(lam_off)));
      CHECK(o->qp == qp_off);
      CHECK(fabs(o->rc_alpha - alpha_off) <= 1e-12 * MAX(1.0, alpha_off));
      CHECK(fabs(o->rc_beta - beta_off) <= 1e-12 * MAX(1.0, fabs(beta_off)));
      CHECK(o->bits == bits_off);
      CHECK(fabs(o->pixels - pix_off) <= 0.0);
    }
    printf("  all-zero ROI + roi-rc matches no-ROI path: stream and last-frame "
           "CTU QP/lambda/model/bits identical OK\n");
    roi_run_free(&r_off); roi_run_free(&r_on);
    api->encoder_close(r_off.enc); api->encoder_close(r_on.enc);
    api->config_destroy(c_off); api->config_destroy(c_on);
  }

  /* --- two encoder instances interleaved must not share state --- */
  {
    kvz_config *ca = new_rc_config(ROI_TEST_W, ROI_TEST_H, 180000, 1);
    kvz_config *cb = new_rc_config(256, 128, 120000, 1);
    CHECK(ca && cb);
    CHECK(opt(ca, "threads", "1")); CHECK(opt(ca, "owf", "0"));
    CHECK(opt(ca, "wpp", "0")); CHECK(opt(ca, "gop", "0"));
    CHECK(opt(cb, "threads", "1")); CHECK(opt(cb, "owf", "0"));
    CHECK(opt(cb, "wpp", "0")); CHECK(opt(cb, "gop", "0"));
    kvz_encoder *ea = api->encoder_open(ca);
    kvz_encoder *eb = api->encoder_open(cb);
    CHECK(ea && eb);

    enum { NI = 6 };
    roi_run_t rA, rB;
    memset(&rA, 0, sizeof(rA));
    memset(&rB, 0, sizeof(rB));
    feedback_ctx_t ctxA = { 1 };
    mapping_ctx_t ctxB = { NI };
    for (int i = 0; i < NI; ++i) {
      kvz_picture *pa = api->picture_alloc(ROI_TEST_W, ROI_TEST_H);
      kvz_picture *pb = api->picture_alloc(256, 128);
      CHECK(pa && pb);
      feedback_make(pa, i, ROI_TEST_W, ROI_TEST_H, &ctxA);
      mapping_make(pb, i, 256, 128, &ctxB);
      CHECK(encode_collect(ea, pa, &rA));
      CHECK(encode_collect(eb, pb, &rB));
      api->picture_free(pa);
      api->picture_free(pb);
    }
    CHECK(rA.nframes == NI);
    CHECK(rB.nframes == NI);
    CHECK(kvz_roi_rc_trace_count(ea) == NI);
    CHECK(kvz_roi_rc_trace_count(eb) == NI);
    for (int i = 0; i < NI; ++i) {
      const kvz_roi_rc_frame_record *ra = kvz_roi_rc_trace_record(ea, i);
      const kvz_roi_rc_frame_record *rb = kvz_roi_rc_trace_record(eb, i);
      CHECK(ra && rb);
      CHECK(ra->ctu_columns == ROI_TEST_COLS && ra->ctu_rows == ROI_TEST_ROWS);
      CHECK(rb->ctu_columns == 4 && rb->ctu_rows == 2);  /* 256x128 */
      double csumA = 0, csumB = 0;
      for (int j = 0; j < ra->num_ctus; ++j) {
        double s = ra->roi_target_bits[j];
        CHECK(isfinite(s) && s > 0);
        csumA += s;
      }
      for (int j = 0; j < rb->num_ctus; ++j) csumB += rb->roi_target_bits[j];
      CHECK(fabs(csumA - ra->B) <= 1e-8 * ra->B);
      CHECK(fabs(csumB - rb->B) <= 1e-8 * rb->B);
      /* Instance A keeps its own 3x3 moving-face map. */
      int pi = i % 6;
      static const int path[6][2] = { {0,0},{1,0},{2,0},{2,1},{1,1},{0,1} };
      int boost_idx = path[pi][1] * ROI_TEST_COLS + path[pi][0];
      CHECK(ra->roi_d[boost_idx] == -12);
      for (int j = 0; j < ra->num_ctus; ++j) {
        if (j != boost_idx) CHECK(ra->roi_d[j] == 6);
      }
      /* B uses the 5x4 changing map mapped onto its 4x2 CTU grid. */
      for (int gy = 0; gy < 2; ++gy) {
        for (int gx = 0; gx < 4; ++gx) {
          int idx = gx + gy * 4;
          int expected = mapping_expected_d_gen(i, gx, gy, 5, 4, 4, 2);
          CHECK(rb->roi_d[idx] == expected);
        }
      }
    }
    printf("  interleaved instances A(192x136) and B(256x128): traces isolated OK\n");

    roi_run_free(&rA); roi_run_free(&rB);
    api->encoder_close(ea); api->encoder_close(eb);
    api->config_destroy(ca); api->config_destroy(cb);
  }

  /* --- CLI surface: --help must mention the new switch --- */
  {
    FILE *p = popen("src/kvazaar --help 2>&1", "r");
    CHECK(p != NULL);
    char line[512];
    int found = 0;
    while (fgets(line, sizeof(line), p)) {
      if (strstr(line, "roi-rc")) found = 1;
    }
    pclose(p);
    CHECK(found);
    printf("  CLI --help documents --roi-rc OK\n");
  }

  printf("ROI_RC compatibility group all checks passed\n");
  return 1;
}

int main(int argc, char **argv)
{
  if (argc != 2) {
    fprintf(stderr, "usage: %s <allocation|feedback|mapping|compatibility>\n", argv[0]);
    return 2;
  }
  api = kvz_api_get(8);
  if (!api) {
    fprintf(stderr, "kvz_api_get(8) failed\n");
    return 2;
  }

  int ok = 0;
  if (!strcmp(argv[1], "allocation")) {
    ok = group_allocation();
  } else if (!strcmp(argv[1], "feedback")) {
    ok = group_feedback();
  } else if (!strcmp(argv[1], "mapping")) {
    ok = group_mapping();
  } else if (!strcmp(argv[1], "compatibility")) {
    ok = group_compatibility();
  } else {
    fprintf(stderr, "unknown group: %s\n", argv[1]);
    return 2;
  }

  if (!ok) {
    fprintf(stderr, "ROI_RC_CASE %s FAIL\n", argv[1]);
    return 1;
  }
  printf("ROI_RC_CASE %s PASS\n", argv[1]);
  return 0;
}

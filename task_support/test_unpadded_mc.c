/*Unpadded external-reference motion-compensation validation.

  This is the repository validation for geometry-aware MC: a caller may
  supply a visible rectangle with a real row stride (and inter-row
  padding) but no replicated edge ring. The new od_mc_plane /
  od_mc_predict_planes path must produce the *final prediction surface*
  bit-for-bit identical to predicting the same visible picture and same
  motion vectors from an independently constructed edge-replicated
  padded reference, through the untouched shared kernel and blend code.

  Coverage required by the task:
   - rectangles with unequal width/height and explicit inter-row padding;
   - fractional (1/8 pel) vectors at all four corners, including negative
     vectors that exercise arithmetic right shift and the two-axis
     rounding of the 6-tap filter;
   - an out-of-phase chroma plane (subsampled geometry, odd dimensions,
     chroma-phase vectors and a rectangular block);
   - a block far from every edge that must keep using the original
     kernel (verified via a vtbl call counter);
   - the two-bytes-per-pixel (FPR) path;
   - per-vertex distinct reference planes and split/OBMC blending;
   - a randomized matrix crossing many geometries, phases and MV ranges.

  Build/run: see task_support/run_unpadded_mc.sh (or run task_support/run.sh).
*/

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/mc.h"
#include "../src/util.h"

#define T_PAD 24
#define T_MAXBLK 64

static int g_failures;
static int g_checks;

static void check(int cond, const char *what) {
  g_checks++;
  if (!cond) {
    g_failures++;
    printf("    FAIL: %s\n", what);
  }
}

/*Deterministic rich content so filters actually exercise coefficients.
  All mixing arithmetic is unsigned 32-bit to avoid signed overflow.*/
static unsigned pat8(int x, int y, unsigned seed) {
  uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u
   + seed * 2246822519u + 0x9e3779b9u;
  h ^= h >> 13;
  h *= 1274126177u;
  h ^= h >> 16;
  return (unsigned)(h >> 24);
}

/*FPR reference samples live at 8 + OD_COEFF_SHIFT = 12 bit depth,
  centered on 128 << 4 = 2048.*/
static int pat16(int x, int y, unsigned seed) {
  uint32_t h = (uint32_t)x * 2246822519u + (uint32_t)y * 3266489917u
   + seed * 668265263u + 0x85ebca6bu;
  h ^= h >> 13;
  h *= 1274126177u;
  h ^= h >> 16;
  return 2048 + (int)(h % 512u) - 256;
}

typedef struct {
  unsigned char *buf;
  int w;
  int h;
  int gap; /*extra pixels of row padding after the visible width*/
  int stride; /*bytes per row*/
  int high;
  od_mc_plane pl;
} bare_plane;

static void bare_init8(bare_plane *b, int w, int h, int gap, unsigned seed) {
  int y;
  int x;
  b->w = w;
  b->h = h;
  b->gap = gap;
  b->high = 0;
  b->stride = w + gap;
  b->buf = (unsigned char *)malloc((size_t)h * b->stride);
  memset(b->buf, 0xa5, (size_t)h * b->stride);
  for (y = 0; y < h; y++) {
    for (x = 0; x < w; x++) {
      b->buf[y * b->stride + x] = (unsigned char)pat8(x, y, seed);
    }
  }
  b->pl.data = b->buf;
  b->pl.xstride = 1;
  b->pl.ystride = b->stride;
  b->pl.width = w;
  b->pl.height = h;
  b->pl.high_depth = 0;
  b->pl.edge_padded = 0;
}

static void bare_init16(bare_plane *b, int w, int h, int gap, unsigned seed) {
  int y;
  int x;
  int row_pixels;
  int16_t *p;
  b->w = w;
  b->h = h;
  b->gap = gap;
  b->high = 1;
  row_pixels = w + gap;
  b->stride = row_pixels * 2;
  b->buf = (unsigned char *)malloc((size_t)h * b->stride);
  memset(b->buf, 0x5a, (size_t)h * b->stride);
  p = (int16_t *)b->buf;
  for (y = 0; y < h; y++) {
    for (x = 0; x < w; x++) {
      p[y * row_pixels + x] = (int16_t)pat16(x, y, seed);
    }
  }
  b->pl.data = b->buf;
  b->pl.xstride = 2;
  b->pl.ystride = b->stride;
  b->pl.width = w;
  b->pl.height = h;
  b->pl.high_depth = 1;
  b->pl.edge_padded = 0;
}

/*Independently constructed edge-replicated reference: a larger buffer
  with a ring of T_PAD pixels on every side, filled by direct
  coordinate clamping (a separate implementation from
  od_img_plane_edge_ext). The visible origin pointer is returned in
  `vis`; the classic kernel is run against that pointer exactly as the
  library runs against its internal padded planes.*/
typedef struct {
  unsigned char *buf;
  unsigned char *vis;
  int stride; /*bytes per padded row*/
  int pw;
  int ph;
  int pad;
} pad_plane;

static void pad_make8(pad_plane *p, const bare_plane *b, int pad, int pgap) {
  int py;
  int px;
  p->pad = pad;
  p->pw = b->w + 2 * pad;
  p->ph = b->h + 2 * pad;
  p->stride = p->pw + pgap;
  p->buf = (unsigned char *)malloc((size_t)p->ph * p->stride);
  memset(p->buf, 0x77, (size_t)p->ph * p->stride);
  for (py = 0; py < p->ph; py++) {
    int cy = py - pad;
    if (cy < 0) cy = 0;
    else if (cy >= b->h) cy = b->h - 1;
    for (px = 0; px < p->pw; px++) {
      int cx = px - pad;
      if (cx < 0) cx = 0;
      else if (cx >= b->w) cx = b->w - 1;
      p->buf[py * p->stride + px] = b->buf[cy * b->stride + cx];
    }
  }
  p->vis = p->buf + (size_t)pad * p->stride + pad;
}

static void pad_make16(pad_plane *p, const bare_plane *b, int pad, int pgap) {
  int py;
  int px;
  int dst_row;
  int src_row;
  int16_t *dst;
  const int16_t *src;
  p->pad = pad;
  p->pw = b->w + 2 * pad;
  p->ph = b->h + 2 * pad;
  p->stride = (p->pw + pgap) * 2;
  p->buf = (unsigned char *)malloc((size_t)p->ph * p->stride);
  memset(p->buf, 0x66, (size_t)p->ph * p->stride);
  dst = (int16_t *)p->buf;
  src = (const int16_t *)b->buf;
  dst_row = p->stride / 2;
  src_row = b->stride / 2;
  for (py = 0; py < p->ph; py++) {
    int cy = py - pad;
    if (cy < 0) cy = 0;
    else if (cy >= b->h) cy = b->h - 1;
    for (px = 0; px < p->pw; px++) {
      int cx = px - pad;
      if (cx < 0) cx = 0;
      else if (cx >= b->w) cx = b->w - 1;
      dst[py * dst_row + px] = src[cy * src_row + cx];
    }
  }
  p->vis = p->buf + (size_t)pad * p->stride + (size_t)pad * 2;
}

static void pad_free(pad_plane *p) { free(p->buf); }
static void bare_free(bare_plane *b) { free(b->buf); }

typedef struct {
  od_state st;
  unsigned char *mc[5];
  int legacy_calls;
} mc_env;

static void count_mc8(od_state *st, unsigned char *dst,
 const unsigned char *src, int systride, int32_t mvx, int32_t mvy,
 int lx, int ly) {
  /*The environment pointer is the mc_env's od_state; recover the counter
    via a global test counter instead of container_of.*/
  extern int g_legacy_calls;
  g_legacy_calls++;
  od_mc_predict1fmv8_c(st, dst, src, systride, mvx, mvy, lx, ly);
}
int g_legacy_calls;

static void env_init(mc_env *e, int high, int counting) {
  int i;
  memset(e, 0, sizeof(*e));
  for (i = 0; i < 5; i++) {
    e->mc[i] = (unsigned char *)calloc(1, T_MAXBLK * T_MAXBLK * 2);
    e->st.mc_buf[i] = e->mc[i];
  }
  if (high) {
    e->st.opt_vtbl.mc_predict1fmv = od_mc_predict1fmv16_c;
    e->st.opt_vtbl.mc_blend_full = od_mc_blend_full16_c;
    e->st.opt_vtbl.mc_blend_full_split = od_mc_blend_full_split16_c;
    e->st.opt_vtbl.mc_blend_multi = od_mc_blend_multi16_c;
    e->st.opt_vtbl.mc_blend_multi_split = od_mc_blend_multi_split16_c;
    memcpy(e->st.opt_vtbl.od_copy_nxn, OD_COPY_NXN_16_C,
     sizeof(OD_COPY_NXN_16_C));
  }
  else {
    e->st.opt_vtbl.mc_predict1fmv = counting ? count_mc8
     : od_mc_predict1fmv8_c;
    e->st.opt_vtbl.mc_blend_full = od_mc_blend_full8_c;
    e->st.opt_vtbl.mc_blend_full_split = od_mc_blend_full_split8_c;
    e->st.opt_vtbl.mc_blend_multi = od_mc_blend_multi8_c;
    e->st.opt_vtbl.mc_blend_multi_split = od_mc_blend_multi_split8_c;
    memcpy(e->st.opt_vtbl.od_copy_nxn, OD_COPY_NXN_8_C,
     sizeof(OD_COPY_NXN_8_C));
  }
  e->legacy_calls = 0;
  g_legacy_calls = 0;
}

static void env_free(mc_env *e) {
  int i;
  for (i = 0; i < 5; i++) free(e->mc[i]);
}

static int cmp_surface8(const unsigned char *a, const unsigned char *b,
 int w, int h, int stride, const char *tag) {
  int y;
  int x;
  for (y = 0; y < h; y++) {
    for (x = 0; x < w; x++) {
      if (a[y * stride + x] != b[y * stride + x]) {
        printf("    mismatch %s at (%d,%d): bare=%u padded=%u\n",
         tag, x, y, a[y * stride + x], b[y * stride + x]);
        return 1;
      }
    }
  }
  return 0;
}

static int cmp_surface16(const int16_t *a, const int16_t *b,
 int w, int h, int stride_pixels, const char *tag) {
  int y;
  int x;
  for (y = 0; y < h; y++) {
    for (x = 0; x < w; x++) {
      if (a[y * stride_pixels + x] != b[y * stride_pixels + x]) {
        printf("    mismatch %s at (%d,%d): bare=%d padded=%d\n",
         tag, x, y, a[y * stride_pixels + x], b[y * stride_pixels + x]);
        return 1;
      }
    }
  }
  return 0;
}

/*Single-MV kernel comparison: bounded clamped plane kernel vs the
  untouched C kernel on the independent padded reference.*/
static int run_kernel8(mc_env *e, const bare_plane *b, const pad_plane *p,
 int bx, int by, int mvx, int mvy, int lx, int ly, int expect_inside) {
  int xb = 1 << lx;
  int yb = 1 << ly;
  int bad = 0;
  unsigned char *out_b = (unsigned char *)malloc((size_t)xb * yb);
  unsigned char *out_p = (unsigned char *)malloc((size_t)xb * yb);
  const unsigned char *src;
  int inside;
  memset(out_b, 0xcc, (size_t)xb * yb);
  memset(out_p, 0xcd, (size_t)xb * yb);
  od_mc_predict1fmv_plane8_c(out_b, &b->pl, bx, by, mvx, mvy, lx, ly);
  src = p->vis + (size_t)by * p->stride + bx;
  od_mc_predict1fmv8_c(&e->st, out_p, src, p->stride, mvx, mvy, lx, ly);
  bad += cmp_surface8(out_b, out_p, xb, yb, xb, "kernel8");
  if (bad) {
    printf("    case8 w=%d h=%d gap=%d stride=%d bx=%d by=%d "
     "mvx=%d mvy=%d lx=%d ly=%d padStride=%d pgap-ish pad=%d\n",
     b->w, b->h, b->gap, b->stride, bx, by, mvx, mvy, lx, ly,
     p->stride, p->pad);
  }
  inside = od_mc_plane_contains(&b->pl, bx, by, mvx, mvy, lx, ly);
  check(inside == expect_inside, "plane containment classification");
  free(out_b);
  free(out_p);
  return bad;
}

static int run_kernel16(mc_env *e, const bare_plane *b, const pad_plane *p,
 int bx, int by, int mvx, int mvy, int lx, int ly, int expect_inside) {
  int xb = 1 << lx;
  int yb = 1 << ly;
  int bad = 0;
  int16_t *out_b = (int16_t *)malloc((size_t)xb * yb * 2);
  int16_t *out_p = (int16_t *)malloc((size_t)xb * yb * 2);
  const unsigned char *src;
  int inside;
  memset(out_b, 0xcc, (size_t)xb * yb * 2);
  memset(out_p, 0xcd, (size_t)xb * yb * 2);
  od_mc_predict1fmv_plane16_c((unsigned char *)out_b, &b->pl, bx, by,
   mvx, mvy, lx, ly);
  src = p->vis + (size_t)by * p->stride + (size_t)bx * 2;
  od_mc_predict1fmv16_c(&e->st, (unsigned char *)out_p, src, p->stride,
   mvx, mvy, lx, ly);
  bad += cmp_surface16(out_b, out_p, xb, yb, xb, "kernel16");
  inside = od_mc_plane_contains(&b->pl, bx, by, mvx, mvy, lx, ly);
  check(inside == expect_inside, "plane containment classification16");
  free(out_b);
  free(out_p);
  return bad;
}

/*Final blended prediction surface, one shared bare plane for all four
  vertices vs the classic od_mc_predict() on the padded replica.*/
static int run_blend8(mc_env *e, const bare_plane *b, const pad_plane *p,
 int bx, int by, const int mvx[4], const int mvy[4],
 int oc, int s, int lx, int ly, int dstgap, const char *tag) {
  int xb = 1 << lx;
  int yb = 1 << ly;
  int dystride = xb + dstgap;
  int bad = 0;
  unsigned char *db = (unsigned char *)calloc((size_t)yb * dystride + 1, 1);
  unsigned char *dp = (unsigned char *)calloc((size_t)yb * dystride + 1, 1);
  const od_mc_plane *pp[4];
  const unsigned char *sp[4];
  int k;
  for (k = 0; k < 4; k++) {
    pp[k] = &b->pl;
    sp[k] = p->vis + (size_t)by * p->stride + bx;
  }
  od_mc_predict_planes(&e->st, db, dystride, pp, bx, by,
   mvx, mvy, oc, s, lx, ly);
  od_mc_predict(&e->st, dp, dystride, sp, p->stride,
   mvx, mvy, oc, s, lx, ly);
  bad += cmp_surface8(db, dp, xb, yb, dystride, tag);
  free(db);
  free(dp);
  return bad;
}

static int run_blend16(mc_env *e, const bare_plane *b, const pad_plane *p,
 int bx, int by, const int mvx[4], const int mvy[4],
 int oc, int s, int lx, int ly, int dstgap, const char *tag) {
  int xb = 1 << lx;
  int yb = 1 << ly;
  int dst_row_pixels = xb + dstgap;
  int dystride = dst_row_pixels * 2;
  int bad = 0;
  int16_t *db = (int16_t *)calloc((size_t)yb * dst_row_pixels + 1, 2);
  int16_t *dp = (int16_t *)calloc((size_t)yb * dst_row_pixels + 1, 2);
  const od_mc_plane *pp[4];
  const unsigned char *sp[4];
  int k;
  for (k = 0; k < 4; k++) {
    pp[k] = &b->pl;
    sp[k] = p->vis + (size_t)by * p->stride + (size_t)bx * 2;
  }
  od_mc_predict_planes(&e->st, (unsigned char *)db, dystride, pp, bx, by,
   mvx, mvy, oc, s, lx, ly);
  od_mc_predict(&e->st, (unsigned char *)dp, dystride, sp, p->stride,
   mvx, mvy, oc, s, lx, ly);
  bad += cmp_surface16(db, dp, xb, yb, dst_row_pixels, tag);
  free(db);
  free(dp);
  return bad;
}

/*Blend with four genuinely different reference planes (per-vertex ref
  selection) against four independently padded replicas.*/
static int run_multi_ref8(mc_env *e, const bare_plane *bs[4],
 const pad_plane *ps[4], int bx, int by,
 const int mvx[4], const int mvy[4], int oc, int s,
 int lx, int ly, const char *tag) {
  int xb = 1 << lx;
  int yb = 1 << ly;
  int dystride = xb + 4;
  int bad = 0;
  unsigned char *db = (unsigned char *)calloc((size_t)yb * dystride, 1);
  unsigned char *dp = (unsigned char *)calloc((size_t)yb * dystride, 1);
  const od_mc_plane *pp[4];
  const unsigned char *sp[4];
  int k;
  for (k = 0; k < 4; k++) {
    pp[k] = &bs[k]->pl;
    sp[k] = ps[k]->vis + (size_t)by * ps[k]->stride + bx;
  }
  od_mc_predict_planes(&e->st, db, dystride, pp, bx, by,
   mvx, mvy, oc, s, lx, ly);
  od_mc_predict(&e->st, dp, dystride, sp, ps[0]->stride,
   mvx, mvy, oc, s, lx, ly);
  bad += cmp_surface8(db, dp, xb, yb, dystride, tag);
  free(db);
  free(dp);
  return bad;
}

static uint32_t rng_state = 0x12345678u;
static int rng(int lo, int hi) {
  uint32_t x = rng_state;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  rng_state = x;
  return lo + (int)(x % (uint32_t)(hi - lo + 1));
}

static int test_corners8(void) {
  enum { W = 37, H = 29, GAP = 7, BLK = 3 };
  static const int ox[4] = {0, W - 8, 0, W - 8};
  static const int oy[4] = {0, 0, H - 8, H - 8};
  static const int mvx[4][4] = {
    {-9, -5, -13, -1},    /*top-left: negative fractional vectors*/
    {11, 15, 7, 23},      /*top-right: positive fractions crossing right*/
    {-9, -5, -13, -1},    /*bottom-left: negative x crossing left*/
    {11, 15, 7, 23}       /*bottom-right: crossing right*/
  };
  static const int mvy[4][4] = {
    {-7, -11, -3, -1},    /*top edge: negative y*/
    {-7, -1, -11, -3},    /*top edge*/
    {11, 15, 7, 23},      /*bottom edge*/
    {11, 15, 7, 23}       /*bottom edge*/
  };
  static const char *cn[4] = {"top-left", "top-right", "bottom-left",
   "bottom-right"};
  bare_plane b;
  pad_plane p;
  mc_env e;
  int c;
  int k;
  int oc;
  int s;
  int bad = 0;
  printf("[1] 8-bit corner fractional vectors, W=%d H=%d stride=%d "
   "(row padding %d)\n", W, H, W + GAP, GAP);
  bare_init8(&b, W, H, GAP, 101);
  pad_make8(&p, &b, T_PAD, 4);
  env_init(&e, 0, 0);
  for (c = 0; c < 4; c++) {
    int mx[4], my[4];
    printf("  corner %s block at (%d,%d)\n", cn[c], ox[c], oy[c]);
    for (k = 0; k < 4; k++) {
      mx[k] = mvx[c][k];
      my[k] = mvy[c][k];
      /*All corner vectors have a tap footprint outside the rectangle.*/
      bad += run_kernel8(&e, &b, &p, ox[c], oy[c], mx[k], my[k],
       BLK, BLK, 0);
    }
    /*Final prediction surface with the normal 4-vertex bilinear blend.*/
    bad += run_blend8(&e, &b, &p, ox[c], oy[c], mx, my, 0, 3,
     BLK, BLK, 5, cn[c]);
    /*Every split-blend weight configuration must stay identical too.*/
    for (oc = 0; oc < 4; oc++) {
      for (s = 0; s < 4; s++) {
        char tag[64];
        snprintf(tag, sizeof(tag), "%s split oc=%d s=%d", cn[c], oc, s);
        bad += run_blend8(&e, &b, &p, ox[c], oy[c], mx, my, oc, s,
         BLK, BLK, 3, tag);
      }
    }
    /*All-four-equal MV exercises the singleref dedup path in the
      classic predictor on the oracle side.*/
    {
      int eqx[4] = {mvx[c][0], mvx[c][0], mvx[c][0], mvx[c][0]};
      int eqy[4] = {mvy[c][0], mvy[c][0], mvy[c][0], mvy[c][0]};
      bad += run_blend8(&e, &b, &p, ox[c], oy[c], eqx, eqy, 0, 3,
       BLK, BLK, 4, "equal-MV singleref");
    }
  }
  env_free(&e);
  pad_free(&p);
  bare_free(&b);
  return bad;
}

static int test_chroma(void) {
  enum { W = 23, H = 17, GAP = 5, BLK = 2 }; /*4x4 chroma blocks*/
  static const int ox[4] = {0, W - 4, 0, W - 4};
  static const int oy[4] = {0, 0, H - 4, H - 4};
  /*Out-of-phase chroma fractions (phases 1,3,5,7) with negative
    vectors and odd chroma dimensions.*/
  static const int mvx[4][4] = {
    {-1, -5, 3, -11},
    {3, 7, 13, -1},
    {-3, -7, 5, -13},
    {5, 11, 3, 15}
  };
  static const int mvy[4][4] = {
    {-3, -1, -7, 5},
    {-5, -3, 1, -9},
    {7, 3, -1, 11},
    {3, 9, -5, 13}
  };
  static const char *cn[4] = {"chroma TL", "chroma TR", "chroma BL",
   "chroma BR"};
  bare_plane b;
  pad_plane p;
  mc_env e;
  int c;
  int k;
  int bad = 0;
  printf("[2] out-of-phase chroma plane W=%d H=%d stride=%d\n",
   W, H, W + GAP);
  bare_init8(&b, W, H, GAP, 202);
  pad_make8(&p, &b, T_PAD, 3);
  env_init(&e, 0, 0);
  for (c = 0; c < 4; c++) {
    int mx[4], my[4];
    printf("  %s at (%d,%d)\n", cn[c], ox[c], oy[c]);
    for (k = 0; k < 4; k++) {
      mx[k] = mvx[c][k];
      my[k] = mvy[c][k];
      bad += run_kernel8(&e, &b, &p, ox[c], oy[c], mx[k], my[k],
       BLK, BLK, 0);
    }
    bad += run_blend8(&e, &b, &p, ox[c], oy[c], mx, my, 0, 3,
     BLK, BLK, 2, cn[c]);
    {
      char tag[64];
      snprintf(tag, sizeof(tag), "%s split", cn[c]);
      bad += run_blend8(&e, &b, &p, ox[c], oy[c], mx, my, c & 3,
       c & 3, BLK, BLK, 2, tag);
    }
  }
  /*Rectangular 8x16 chroma block (log_x=3, log_y=4) hugging the left
    and bottom edges: covers non-square two-stage loops.*/
  bad += run_kernel8(&e, &b, &p, 0, 1, -3, 13, 3, 4, 0);
  {
    int mx[4] = {-3, -1, 5, 3};
    int my[4] = {13, 11, 15, 9};
    bad += run_blend8(&e, &b, &p, 0, 1, mx, my, 1, 1, 3, 4, 2,
     "rectangular 8x16 chroma edge");
  }
  /*Chromatic MVs as produced by OD_DIV_POW2_RE() from luma 1/8 vectors
    after 4:2:0 decimation; the rounding must be preserved end to end.*/
  {
    static const int lmv[][2] = {{17, 13}, {-19, 21}, {23, -15}, {-7, -23}};
    for (k = 0; k < 4; k++) {
      int cx = OD_DIV_POW2_RE(lmv[k][0], 1);
      int cy = OD_DIV_POW2_RE(lmv[k][1], 1);
      bad += run_kernel8(&e, &b, &p, 0, 0, cx, cy, BLK, BLK, 0);
    }
  }
  env_free(&e);
  pad_free(&p);
  bare_free(&b);
  return bad;
}

static int test_highdepth16(void) {
  enum { W = 41, H = 31, GAP = 4 };
  bare_plane b;
  pad_plane p;
  mc_env e;
  int bad = 0;
  printf("[3] two-bytes-per-pixel FPR path W=%d H=%d byte-stride=%d\n",
   W, H, (W + GAP) * 2);
  bare_init16(&b, W, H, GAP, 303);
  pad_make16(&p, &b, T_PAD, 3);
  env_init(&e, 1, 0);
  /*Top-left 8x8 with negative fractional vectors.*/
  bad += run_kernel16(&e, &b, &p, 0, 0, -11, -9, 3, 3, 0);
  bad += run_blend16(&e, &b, &p, 0, 0,
   (int[4]){-11, -5, -13, -1}, (int[4]){-9, -11, -3, -1},
   0, 3, 3, 3, 4, "16bit TL corner blend");
  /*Bottom-right 16x16 crossing both edges with positive fractions.*/
  bad += run_kernel16(&e, &b, &p, W - 16, H - 16, 13, 13, 4, 4, 0);
  bad += run_blend16(&e, &b, &p, W - 16, H - 16,
   (int[4]){13, 15, 7, 23}, (int[4]){13, 11, 15, 7},
   0, 3, 4, 4, 3, "16bit BR 16x16 blend");
  /*Interior 16x16 far from edges: original kernel, classified inside.*/
  bad += run_kernel16(&e, &b, &p, 12, 9, 37, -19, 4, 4, 1);
  bad += run_blend16(&e, &b, &p, 12, 9,
   (int[4]){37, 29, 41, 33}, (int[4]){-19, -23, -15, -11},
   0, 3, 4, 4, 6, "16bit interior blend");
  /*Full-pel negative vector crossing the left edge: clamped copy.*/
  bad += run_kernel16(&e, &b, &p, 0, 4, -1, 0, 3, 3, 0);
  env_free(&e);
  pad_free(&p);
  bare_free(&b);
  return bad;
}

static int test_interior_and_dispatch(void) {
  enum { W = 72, H = 56, GAP = 13 };
  bare_plane b;
  pad_plane p;
  mc_env e;
  int bad = 0;
  int mx[4] = {29, 31, 27, 33};
  int my[4] = {-23, -21, -25, -19};
  printf("[4] interior 32x32 block far from edges W=%d H=%d stride=%d\n",
   W, H, W + GAP);
  bare_init8(&b, W, H, GAP, 404);
  pad_make8(&p, &b, T_PAD, 4);
  env_init(&e, 0, 0);
  /*Footprint (21..57) x (7..43) is wholly inside 72x56.*/
  bad += run_kernel8(&e, &b, &p, 20, 12, 29, -23, 5, 5, 1);
  bad += run_kernel8(&e, &b, &p, 20, 12, 0, 0, 5, 5, 1);
  bad += run_blend8(&e, &b, &p, 20, 12, mx, my, 0, 3, 5, 5, 8,
   "interior 32x32 final surface");
  env_free(&e);
  pad_free(&p);
  bare_free(&b);

  /*Dispatch policy with a counting legacy-kernel wrapper.*/
  printf("[5] dispatch policy: in-plane uses original kernel, edge uses "
   "bounded, edge_padded always legacy\n");
  bare_init8(&b, W, H, GAP, 405);
  pad_make8(&p, &b, T_PAD, 4);
  env_init(&e, 0, 1);
  g_legacy_calls = 0;
  {
    const od_mc_plane *pp[4] = {&b.pl, &b.pl, &b.pl, &b.pl};
    unsigned char *dst = (unsigned char *)calloc(32 * (32 + 8), 1);
    od_mc_predict_planes(&e.st, dst, 32 + 8, pp, 20, 12, mx, my,
     0, 3, 5, 5);
    check(g_legacy_calls == 4, "interior block dispatches 4 legacy kernels");
    free(dst);
  }
  g_legacy_calls = 0;
  {
    int cx[4] = {-9, -5, -13, -1};
    int cy[4] = {-7, -11, -3, -1};
    const od_mc_plane *pp[4] = {&b.pl, &b.pl, &b.pl, &b.pl};
    unsigned char *dst = (unsigned char *)calloc(8 * (8 + 4), 1);
    od_mc_predict_planes(&e.st, dst, 8 + 4, pp, 0, 0, cx, cy,
     0, 3, 3, 3);
    check(g_legacy_calls == 0, "corner edge block uses 0 legacy kernels");
    free(dst);
  }
  g_legacy_calls = 0;
  {
    /*Descriptor marking the independent padded reference as edge-extended:
      the original kernel must be used directly even though the same
      corner vectors leave the visible rectangle.*/
    od_mc_plane ppad;
    const od_mc_plane *pp[4];
    int cx[4] = {-9, -5, -13, -1};
    int cy[4] = {-7, -11, -3, -1};
    unsigned char *dst = (unsigned char *)calloc(8 * (8 + 4), 1);
    memset(&ppad, 0, sizeof(ppad));
    ppad.data = p.vis;
    ppad.xstride = 1;
    ppad.ystride = p.stride;
    ppad.width = W;
    ppad.height = H;
    ppad.edge_padded = 1;
    pp[0] = pp[1] = pp[2] = pp[3] = &ppad;
    od_mc_predict_planes(&e.st, dst, 8 + 4, pp, 0, 0, cx, cy,
     0, 3, 3, 3);
    check(g_legacy_calls == 4, "edge_padded plane keeps legacy kernel");
    free(dst);
  }
  env_free(&e);
  pad_free(&p);
  bare_free(&b);
  return bad;
}

static int test_multi_ref_and_init(void) {
  enum { W = 48, H = 40, GAP = 6 };
  bare_plane bs[4];
  pad_plane ps[4];
  mc_env e;
  int k;
  int bad = 0;
  int mvx[4] = {-6, 10, -14, 18};
  int mvy[4] = {-8, -4, 12, 16};
  printf("[6] four distinct reference planes / per-vertex ref selection\n");
  env_init(&e, 0, 0);
  for (k = 0; k < 4; k++) {
    bare_init8(&bs[k], W, H, GAP, 500u + (unsigned)k * 17u);
    pad_make8(&ps[k], &bs[k], T_PAD, 3);
  }
  /*Block at (2,2) 16x16; vertices pick four different surfaces and the
    vectors sweep corners/edges.*/
  bad += run_multi_ref8(&e, (const bare_plane *[4]){&bs[0], &bs[1],
   &bs[2], &bs[3]}, (const pad_plane *[4]){&ps[0], &ps[1], &ps[2],
   &ps[3]}, 2, 2, mvx, mvy, 0, 3, 4, 4, "multi-ref blend");
  bad += run_multi_ref8(&e, (const bare_plane *[4]){&bs[0], &bs[1],
   &bs[2], &bs[3]}, (const pad_plane *[4]){&ps[0], &ps[1], &ps[2],
   &ps[3]}, 0, 0, mvx, mvy, 2, 1, 3, 3, "multi-ref split blend");
  for (k = 0; k < 4; k++) {
    pad_free(&ps[k]);
    bare_free(&bs[k]);
  }
  env_free(&e);

  /*od_mc_plane_init() from a daala_image plane carries the real
    rectangle and strides (the wiring used by the shared state path).*/
  {
    daala_image img;
    daala_image_plane pl0;
    od_mc_plane desc;
    bare_plane b;
    bare_init8(&b, 53, 37, 9, 606);
    memset(&img, 0, sizeof(img));
    memset(&pl0, 0, sizeof(pl0));
    pl0.data = b.buf;
    pl0.xdec = 0;
    pl0.ydec = 0;
    pl0.xstride = 1;
    pl0.ystride = b.stride;
    pl0.bitdepth = 8;
    img.planes[0] = pl0;
    img.nplanes = 1;
    img.width = 53;
    img.height = 37;
    od_mc_plane_init(&desc, &img, 0, 0);
    check(desc.data == b.buf, "plane init data");
    check(desc.xstride == 1 && desc.ystride == b.stride, "plane init stride");
    check(desc.width == 53 && desc.height == 37, "plane init rectangle");
    check(desc.high_depth == 0 && desc.edge_padded == 0,
     "plane init flags");
    bare_free(&b);
  }
  return bad;
}

static int test_fuzz8(void) {
  mc_env e;
  int i;
  int edge_cases = 0;
  int inside_cases = 0;
  int bad = 0;
  printf("[7] randomized 8-bit geometry/MV matrix (260 square kernel + "
   "30 rectangular fractional kernel + 40 blend)\n");
  env_init(&e, 0, 0);
  /*Square blocks: the legacy full-pel path uses the square copy table,
    so the oracle is a complete reference for every MV phase.*/
  for (i = 0; i < 260; i++) {
    bare_plane b;
    pad_plane p;
    int w = rng(12, 96);
    int h = rng(12, 72);
    int gap = rng(0, 12);
    int l = rng(2, 3);
    int xb = 1 << l;
    int bx = rng(0, w - xb);
    int by = rng(0, h - xb);
    int mvx = rng(-48, 64);
    int mvy = rng(-48, 64);
    int inside;
    bare_init8(&b, w, h, gap, (unsigned)(rng(1, 1 << 30)));
    pad_make8(&p, &b, T_PAD, rng(0, 6));
    inside = od_mc_plane_contains(&b.pl, bx, by, mvx, mvy, l, l);
    if (inside) inside_cases++; else edge_cases++;
    bad += run_kernel8(&e, &b, &p, bx, by, mvx, mvy, l, l, inside);
    pad_free(&p);
    bare_free(&b);
  }
  /*Rectangular blocks with at least one fractional axis: both two-stage
    filter loops are fully rectangular in the legacy kernel, so the
    padded oracle is valid and this exercises the two filter passes'
    distinct horizontal/vertical support ranges on odd-sized blocks.*/
  for (i = 0; i < 30; i++) {
    bare_plane b;
    pad_plane p;
    int w = rng(16, 96);
    int h = rng(20, 72);
    int gap = rng(0, 12);
    int lx = rng(2, 3);
    int ly = rng(3, 4);
    int xb = 1 << lx;
    int yb = 1 << ly;
    int bx = rng(0, w - xb);
    int by = rng(0, h - yb);
    int mvx = rng(-40, 56) | 1; /*force a nonzero x phase*/
    int mvy = rng(-40, 56);
    int inside;
    bare_init8(&b, w, h, gap, (unsigned)(rng(1, 1 << 30)));
    pad_make8(&p, &b, T_PAD, rng(0, 6));
    inside = od_mc_plane_contains(&b.pl, bx, by, mvx, mvy, lx, ly);
    if (inside) inside_cases++; else edge_cases++;
    bad += run_kernel8(&e, &b, &p, bx, by, mvx, mvy, lx, ly, inside);
    pad_free(&p);
    bare_free(&b);
  }
  for (i = 0; i < 40; i++) {
    bare_plane b;
    pad_plane p;
    int w = rng(16, 80);
    int h = rng(16, 64);
    int gap = rng(0, 10);
    int l = rng(2, 4);
    int xb = 1 << l;
    int bx = rng(0, w - xb);
    int by = rng(0, h - xb);
    int mvx[4];
    int mvy[4];
    int k;
    int oc = rng(0, 3);
    int s = rng(0, 3);
    bare_init8(&b, w, h, gap, (unsigned)(rng(1, 1 << 30)));
    pad_make8(&p, &b, T_PAD, rng(0, 6));
    for (k = 0; k < 4; k++) {
      mvx[k] = rng(-40, 56);
      mvy[k] = rng(-40, 56);
    }
    bad += run_blend8(&e, &b, &p, bx, by, mvx, mvy, oc, s, l, l,
     rng(0, 6), "fuzz blend");
    pad_free(&p);
    bare_free(&b);
  }
  printf("    fuzz classification: %d edge-touching, %d fully inside\n",
   edge_cases, inside_cases);
  check(edge_cases > 40, "fuzz exercised a substantial number of edge cases");
  env_free(&e);
  return bad;
}

static int test_fuzz16(void) {
  mc_env e;
  int i;
  int bad = 0;
  printf("[8] randomized 16-bit geometry/MV matrix (60 cases)\n");
  env_init(&e, 1, 0);
  for (i = 0; i < 60; i++) {
    bare_plane b;
    pad_plane p;
    int w = rng(12, 80);
    int h = rng(12, 60);
    int gap = rng(0, 8);
    int l = rng(2, 3);
    int xb = 1 << l;
    int bx = rng(0, w - xb);
    int by = rng(0, h - xb);
    int mvx = rng(-40, 56);
    int mvy = rng(-40, 56);
    int inside;
    bare_init16(&b, w, h, gap, (unsigned)(rng(1, 1 << 30)));
    pad_make16(&p, &b, T_PAD, rng(0, 4));
    inside = od_mc_plane_contains(&b.pl, bx, by, mvx, mvy, l, l);
    bad += run_kernel16(&e, &b, &p, bx, by, mvx, mvy, l, l, inside);
  }
  env_free(&e);
  return bad;
}

static int test_exhaustive_phases(void) {
  /*Every one of the 8x8 fractional phase pairs at both a top-left and a
    bottom-right corner, for both the byte and two-byte kernels. This
    exhaustively exercises the two horizontal/vertical filter passes and
    their combined rounding, including the p=0 integer cases and negative
    integer origins.*/
  enum { W8 = 37, H8 = 29, GAP8 = 7 };
  bare_plane b8;
  pad_plane p8;
  mc_env e8;
  int px;
  int py;
  int bad = 0;
  printf("[9] exhaustive 8x8 phase-pair corner matrix (8+8 phases x2 "
   "corners x2 depths)\n");
  bare_init8(&b8, W8, H8, GAP8, 909);
  pad_make8(&p8, &b8, T_PAD, 4);
  env_init(&e8, 0, 0);
  for (py = 0; py < 8; py++) {
    for (px = 0; px < 8; px++) {
      /*TL: integer origin -1 with phase px/py encoded as -8+phase, so
        negative vectors and all phases (including 000) are covered.*/
      bad += run_kernel8(&e8, &b8, &p8, 0, 0, -8 + px, -8 + py,
       3, 3, 0);
      /*BR: block aligned to the bottom-right of the 37x29 rectangle;
        integer origin +1 with positive phase pushes every pair past the
        right/bottom edge.*/
      bad += run_kernel8(&e8, &b8, &p8, W8 - 8, H8 - 8, 8 + px, 8 + py,
       3, 3, 0);
    }
  }
  env_free(&e8);
  pad_free(&p8);
  bare_free(&b8);

  {
    enum { W16 = 41, H16 = 31, GAP16 = 4 };
    bare_plane b16;
    pad_plane p16;
    mc_env e16;
    bare_init16(&b16, W16, H16, GAP16, 919);
    pad_make16(&p16, &b16, T_PAD, 3);
    env_init(&e16, 1, 0);
    for (py = 0; py < 8; py++) {
      for (px = 0; px < 8; px++) {
        bad += run_kernel16(&e16, &b16, &p16, 0, 0, -8 + px, -8 + py,
         3, 3, 0);
        bad += run_kernel16(&e16, &b16, &p16, W16 - 8, H16 - 8,
         8 + px, 8 + py, 3, 3, 0);
      }
    }
    env_free(&e16);
    pad_free(&p16);
    bare_free(&b16);
  }
  return bad;
}

int main(void) {
  int bad = 0;
  printf("daala unpadded external-reference MC validation\n");
  bad += test_corners8();
  bad += test_chroma();
  bad += test_highdepth16();
  bad += test_interior_and_dispatch();
  bad += test_multi_ref_and_init();
  bad += test_fuzz8();
  bad += test_fuzz16();
  bad += test_exhaustive_phases();
  printf("\n%d checks, %d failures (scenario mismatches: %d)\n",
   g_checks, g_failures, bad);
  if (bad == 0 && g_failures == 0) {
    puts("UNPADDED MC TESTS PASSED: bare stride-padded planes match "
     "independently padded references value-for-value");
    return 0;
  }
  printf("UNPADDED MC TESTS FAILED\n");
  return 1;
}

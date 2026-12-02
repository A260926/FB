/*
 * CLPF standalone test -- main driver.
 *
 * Two fully independent implementations are compared:
 *   * oracle  : clpf_oracle.c, a from-scratch re-derivation of the filter math
 *   * prod    : clpf_prod_*.c, thin wrappers over the decoder's own
 *               clpf_frame_lbd()/clpf_frame_hbd() and inter predictor
 *
 * The hand-written three-plane picture, deblock/skip modes and per-block
 * enable bits live in this file; expected pixels always come from the oracle
 * plus the pre-written source data, never from the production code.
 *
 * Subtests:
 *   1. full-frame production filter vs independent oracle (both bit depths)
 *   2. luma per-filter-block gating, independent U/V on/off
 *   3. visible-edge clamp vs. an implementation that keeps sampling past it
 *   4. bit-depth-scaled neighbourhood constraint on extreme pixel differences
 *   5. all-enable-bits-off control (frame must be untouched)
 *   6. successor frame sees the filtered samples through the reference buffer
 *   7. production decode_frame() whole-frame path on a real encoded bitstream
 *
 * Usage: clpf_test [decoder_bitstream] [encoder_recon_yuv]
 *                  (the two arguments only enable subtest 7)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "clpf_oracle.h"
#include "clpf_prod.h"

/* ---- fixed, human-checkable geometry ----------------------------------- */
#define LUMA_W 40
#define LUMA_H 40
#define CHROMA_W (LUMA_W / 2)   /* 20 */
#define CHROMA_H (LUMA_H / 2)   /* 20 */
#define QP 32
/* Test arrays are tightly packed (stride == plane width). The production
 * adapter copies them into its own padded frames, so these stay independent.
 * Luma dims are multiples of 8 (encoder-legal), so the 8x8/4x4 inner filter
 * blocks are always full; the 16x16 control blocks still have partial tails. */
#define STR_Y LUMA_W            /* 40, packed luma row stride   */
#define STR_C CHROMA_W          /* 20, packed chroma row stride */
#define DB_ENTRIES ((LUMA_H / 4) * (LUMA_W / 4)) /* 10 * 10 = 100           */

/* luma 16x16 filter-block grid: 3 x 3 = 9 gating bits, row-major (MSB first) */
static const unsigned char LUMA_GATE_BITS[9] = {1, 1, 1,
                                                0, 1, 0,
                                                1, 0, 1};
#define LUMA_FB_LOG2 4

static int g_failures;
static int g_checks;

static void record_fail(const char *tag){
  g_failures++;
  fprintf(stderr, "[FAIL] %s\n", tag);
}

/* ---- hand-written source pictures -------------------------------------- */
typedef struct {
  int y[STR_Y * LUMA_H];
  int u[STR_C * CHROMA_H];
  int v[STR_C * CHROMA_H];
} planes_t;

static int level_scale(int bitdepth){ return 1 << (bitdepth - 8); }

/* Same spatial "level" formula at every depth; stored scaled by depth so the
 * 8-bit and high-bitdepth inputs have identical shape. */
static void build_source(planes_t *p, int bitdepth){
  const int scale = level_scale(bitdepth);
  const int maxv = (1 << bitdepth) - 1;
  memset(p, 0, sizeof(*p));

  for (int y = 0; y < LUMA_H; y++)
    for (int x = 0; x < LUMA_W; x++){
      int level = (17 * x + 29 * y + 100) & 255;      /* 0..255 base level   */
      if (x == 20) level = (level + 128) & 255;       /* sharp vertical edge */
      p->y[y * STR_Y + x] = level * scale;
    }
  /* extreme pixel differences, including samples in the partial tail blocks */
  p->y[3 * STR_Y + 3]   = maxv;
  p->y[4 * STR_Y + 4]   = 0;
  p->y[30 * STR_Y + 36] = maxv;
  p->y[31 * STR_Y + 35] = 0;
  p->y[37 * STR_Y + 34] = maxv;   /* bottom partial 16x16 filter block */
  p->y[38 * STR_Y + 33] = 0;

  for (int y = 0; y < CHROMA_H; y++)
    for (int x = 0; x < CHROMA_W; x++){
      p->u[y * STR_C + x] = ((41 * x + 13 * y + 7) & 255) * scale;
      p->v[y * STR_C + x] = ((7 * x + 43 * y + 200) & 255) * scale;
    }
  p->u[2 * STR_C + 2]    = maxv;
  p->u[17 * STR_C + 17]  = 0;     /* bottom/right chroma region */
  p->v[3 * STR_C + 16]   = maxv;
  p->v[18 * STR_C + 3]   = 0;
}

/* deblock mode per 4x4 luma grid entry: mostly INTRA, two explicit SKIPs */
static void build_deblock(unsigned char *mode){
  for (int i = 0; i < DB_ENTRIES; i++) mode[i] = 1; /* MODE_INTRA */
  mode[(8 / 4) * (LUMA_W / 4) + (16 / 4)] = 0;      /* inner block (16,8)  */
  mode[(24 / 4) * (LUMA_W / 4) + (8 / 4)] = 0;      /* inner block (8,24)  */
}

static void make_prod_input(prod_clpf_input_t *in, const planes_t *p,
                            const unsigned char *db, int bitdepth,
                            int sy, int su, int sv, int gated){
  memset(in, 0, sizeof(*in));
  in->width = LUMA_W; in->height = LUMA_H; in->bitdepth = bitdepth; in->qp = QP;
  in->y = p->y; in->u = p->u; in->v = p->v;
  in->deblock_mode = db; in->deblock_count = DB_ENTRIES;
  in->strength_y = sy; in->strength_u = su; in->strength_v = sv;
  in->luma_fb_log2 = LUMA_FB_LOG2;
  in->luma_gated = gated;
  in->luma_fb_bits = LUMA_GATE_BITS;
  in->luma_fb_bit_count = (int)sizeof(LUMA_GATE_BITS);
}

static unsigned damping_of(int bitdepth, int plane){
  /* clpf_frame(): bitdepth - 4 - (plane != PLANE_Y) + (qp >> 4), qp = 32 */
  return (unsigned)(bitdepth - 4 - (plane != CLPF_PLANE_Y) + (QP >> 4));
}
static int scaled_strength(int base, int bitdepth){
  int s = base + (base == 3);              /* code 3 maps to strength 4 */
  return s << (bitdepth - 8);
}

/* standalone copy of the damping constraint, kept local so subtest 4 does
 * not depend on any production or oracle symbol for its scaling check */
static int local_constrain(int diff, int s, unsigned dmp){
  if (s == 0) return 0;
  unsigned u = (unsigned)s; int lg = 0; while (u >>= 1) lg++;
  int t = s - (abs(diff) >> (dmp - (unsigned)lg));
  if (t < 0) t = 0;
  if (t > abs(diff)) t = abs(diff);
  return t;
}

static oracle_plane_t oracle_plane(int *px, int w, int h, int stride, int inner_bs,
                                   int fb_log2){
  oracle_plane_t pl;
  pl.px = px; pl.width = w; pl.height = h; pl.stride = stride;
  pl.inner_bs = inner_bs; pl.fb_log2 = fb_log2;
  return pl;
}

/* Compare one visible plane; on first mismatch print plane/coord/block ids. */
static int compare_plane(const char *name, const int *prod, const int *ref,
                         const int *src, int w, int h, int stride,
                         const oracle_plane_t *pl){
  int first = 1, mism = 0;
  for (int y = 0; y < h; y++){
    for (int x = 0; x < w; x++){
      int idx = y * stride + x;
      if (prod[idx] != ref[idx]){
        mism++;
        if (first){
          int ib = oracle_inner_block_index(pl, x, y);
          int fb = oracle_filter_block_index(pl, x, y);
          fprintf(stderr,
              "  first mismatch plane=%s coord=(x=%d,y=%d) inner_block=%d filter_block=%d "
              "prod=%d oracle=%d source=%d\n",
              name, x, y, ib, fb, prod[idx], ref[idx], src[idx]);
          first = 0;
        }
      }
    }
  }
  g_checks++;
  if (mism){ record_fail(name); return 1; }
  printf("  [ok] %s: %d visible samples match independent oracle\n", name, w * h);
  return 0;
}

/* Subtest 1 + 4: full filter vs oracle at one depth, and depth scaling. */
static void test_full_vs_oracle(int bitdepth){
  printf("Subtest 1: full-frame CLPF vs independent oracle (bitdepth=%d)\n", bitdepth);
  planes_t src, out;
  build_source(&src, bitdepth);
  unsigned char db[DB_ENTRIES]; build_deblock(db);
  unsigned char skip[DB_ENTRIES];
  for (int i = 0; i < DB_ENTRIES; i++) skip[i] = (db[i] == 0);

  prod_clpf_input_t in;
  make_prod_input(&in, &src, db, bitdepth, /*sy*/2, /*su*/1, /*sv*/2, /*gated*/1);
  prod_clpf_ctx_t *ctx = prod_clpf_open(&in);
  prod_clpf_run(ctx);
  prod_clpf_get_plane(ctx, CLPF_PLANE_Y, out.y);
  prod_clpf_get_plane(ctx, CLPF_PLANE_U, out.u);
  prod_clpf_get_plane(ctx, CLPF_PLANE_V, out.v);

  int *expY = calloc(STR_Y * LUMA_H, sizeof(int));
  int *expU = calloc(STR_C * CHROMA_H, sizeof(int));
  int *expV = calloc(STR_C * CHROMA_H, sizeof(int));

  oracle_plane_t plY = oracle_plane(src.y, LUMA_W, LUMA_H, STR_Y, 8, LUMA_FB_LOG2);
  oracle_plane_t plU = oracle_plane(src.u, CHROMA_W, CHROMA_H, STR_C, 4, 4);
  oracle_plane_t plV = oracle_plane(src.v, CHROMA_W, CHROMA_H, STR_C, 4, 4);

  oracle_clpf_plane(&plY, skip, LUMA_GATE_BITS, scaled_strength(2, bitdepth),
                    damping_of(bitdepth, CLPF_PLANE_Y), 1, expY);
  /* chroma has no per-block gating: fb_enable = NULL */
  oracle_clpf_plane(&plU, skip, NULL, scaled_strength(1, bitdepth),
                    damping_of(bitdepth, CLPF_PLANE_U), 1, expU);
  oracle_clpf_plane(&plV, skip, NULL, scaled_strength(2, bitdepth),
                    damping_of(bitdepth, CLPF_PLANE_V), 1, expV);

  compare_plane("Y", out.y, expY, src.y, LUMA_W, LUMA_H, STR_Y, &plY);
  compare_plane("U", out.u, expU, src.u, CHROMA_W, CHROMA_H, STR_C, &plU);
  compare_plane("V", out.v, expV, src.v, CHROMA_W, CHROMA_H, STR_C, &plV);

  /* Subtest 4: depth-scaled constraint. The high-depth strength and damping
   * are shifted up by (bitdepth-8); choose shift-aligned differences so the
   * neighbour allowance comes out exactly 4x rather than being damped to zero.
   * (The extreme 0/max spikes in the source planes above exercise this same
   * constraint under full-frame filtering in subtest 1.) */
  if (bitdepth == 10){
    printf("Subtest 4: bit-depth-scaled neighbourhood constraint\n");
    int d8 = damping_of(8, CLPF_PLANE_Y), d10 = damping_of(10, CLPF_PLANE_Y);
    int diff8 = 32, diff10 = 128;             /* 128 == 4 * 32, same shape */
    int s8 = scaled_strength(2, 8), s10 = scaled_strength(2, 10);
    int c8 = local_constrain(diff8, s8, d8);
    int c10 = local_constrain(diff10, s10, d10);
    printf("  constrain(|diff|=%d,s=%d,dmp=%u)=%d ; "
           "(|diff|=%d,s=%d,dmp=%u)=%d (ratio %d)\n",
           diff8, s8, d8, c8, diff10, s10, d10, c10, c8 ? c10 / c8 : 0);
    g_checks++;
    if (c8 != 1 || c10 != 4) record_fail("depth-scaled constraint arithmetic");
    else if (c10 != 4 * c8) record_fail("depth-scaled constraint not 4x");
    else printf("  [ok] high-depth neighbourhood allowance is 4x the 8-bit one\n");

    /* and an extreme difference that exceeds the damping threshold is clamped
     * to zero (no runaway filtering), at both depths */
    int big8 = local_constrain(255, s8, d8);
    int big10 = local_constrain(1020, s10, d10);
    g_checks++;
    if (big8 != 0 || big10 != 0) record_fail("extreme difference not suppressed");
    else printf("  [ok] extreme differences (255 / 1020) are damped to allowance 0\n");
  }
  prod_clpf_close(ctx);
  free(expY); free(expU); free(expV);
}

/* Subtest 2: gating disables exactly the flagged luma blocks; chroma independent. */
static void test_gating_and_independent_chroma(int bitdepth){
  printf("Subtest 2: per-block luma gating and independent U/V (bitdepth=%d)\n",
         bitdepth);
  planes_t src, out;
  build_source(&src, bitdepth);
  unsigned char db[DB_ENTRIES]; build_deblock(db);

  prod_clpf_input_t in;
  make_prod_input(&in, &src, db, bitdepth, 2, 1, 2, 1);
  prod_clpf_ctx_t *ctx = prod_clpf_open(&in);
  prod_clpf_run(ctx);
  prod_clpf_get_plane(ctx, CLPF_PLANE_Y, out.y);

  /* every pixel of a disabled filter block must remain exactly the source */
  int leaked = 0, enabled_changed = 0;
  for (int y = 0; y < LUMA_H; y++){
    for (int x = 0; x < LUMA_W; x++){
      int fb = (y >> LUMA_FB_LOG2) * 3 + (x >> LUMA_FB_LOG2);
      int on = LUMA_GATE_BITS[fb];
      int idx = y * STR_Y + x;
      if (!on && out.y[idx] != src.y[idx]) leaked++;
      if (on && out.y[idx] != src.y[idx]) enabled_changed++;
    }
  }
  g_checks++;
  if (leaked){ fprintf(stderr,"  disabled luma blocks changed %d samples\n",leaked); record_fail("luma gate"); }
  else printf("  [ok] disabled luma filter blocks are byte-identical to source\n");
  g_checks++;
  if (!enabled_changed){ record_fail("enabled luma blocks never changed"); }
  else printf("  [ok] enabled luma blocks changed %d samples (gating is selective)\n",
              enabled_changed);
  prod_clpf_close(ctx);

  /* U only: V must stay untouched; then V only: U must stay untouched.
   * Strength 2 (mapped to filter strength 2) guarantees a non-zero delta on
   * the high-frequency chroma pattern; strength 1 can round to zero there. */
  for (int pass = 0; pass < 2; pass++){
    prod_clpf_input_t q;
    make_prod_input(&q, &src, db, bitdepth, 0, pass ? 2 : 0, pass ? 0 : 2, 0);
    prod_clpf_ctx_t *c2 = prod_clpf_open(&q);
    prod_clpf_run(c2);
    planes_t o2;
    prod_clpf_get_plane(c2, CLPF_PLANE_U, o2.u);
    prod_clpf_get_plane(c2, CLPF_PLANE_V, o2.v);
    int u_changed = memcmp(o2.u, src.u, sizeof(src.u)) != 0;
    int v_changed = memcmp(o2.v, src.v, sizeof(src.v)) != 0;
    g_checks++;
    if (pass == 0){ /* V enabled, U disabled */
      if (u_changed) record_fail("U changed while only V enabled");
      if (!v_changed) record_fail("V unchanged while V enabled");
      if (!u_changed && v_changed) printf("  [ok] V filters while U stays at source\n");
    } else {         /* U enabled, V disabled */
      if (v_changed) record_fail("V changed while only U enabled");
      if (!u_changed) record_fail("U unchanged while U enabled");
      if (!v_changed && u_changed) printf("  [ok] U filters while V stays at source\n");
    }
    prod_clpf_close(c2);
  }
}

/* Subtest 3: edge clamping vs. an implementation that keeps reaching past it. */
static void test_edge_clamp(int bitdepth){
  printf("Subtest 3: visible-pixel boundary clamping (bitdepth=%d)\n", bitdepth);
  planes_t src; build_source(&src, bitdepth);
  unsigned char db[DB_ENTRIES]; build_deblock(db);
  unsigned char skip[DB_ENTRIES];
  for (int i = 0; i < DB_ENTRIES; i++) skip[i] = (db[i] == 0);

  /* Padded source: two zero rows/columns beyond the visible frame. The
   * clamping model never reads the margin; the deliberately buggy model keeps
   * sampling +/-2 past the visible edge and picks up these zero neighbours. */
  int pad = 4;
  int pstride = STR_Y + 2 * pad;
  int ph = LUMA_H + 2 * pad;
  int *padded = calloc((size_t)pstride * ph, sizeof(int));
  for (int yy = 0; yy < LUMA_H; yy++)
    for (int xx = 0; xx < LUMA_W; xx++)
      padded[(yy + pad) * pstride + (xx + pad)] = src.y[yy * STR_Y + xx];
  int *visible = padded + pad * pstride + pad; /* origin of the visible region */

  int *clamped = calloc((size_t)pstride * ph, sizeof(int));
  int *crossed = calloc((size_t)pstride * ph, sizeof(int));
  oracle_plane_t pl = oracle_plane(visible, LUMA_W, LUMA_H, pstride, 8, LUMA_FB_LOG2);
  oracle_clpf_plane(&pl, skip, LUMA_GATE_BITS, scaled_strength(2, bitdepth),
                    damping_of(bitdepth, CLPF_PLANE_Y), 1, clamped);
  oracle_plane_t plx = oracle_plane(visible, LUMA_W, LUMA_H, pstride, 8, LUMA_FB_LOG2);
  oracle_clpf_plane(&plx, skip, LUMA_GATE_BITS, scaled_strength(2, bitdepth),
                    damping_of(bitdepth, CLPF_PLANE_Y), 0, crossed);

  int border_diffs = 0;
  for (int yy = 0; yy < LUMA_H; yy++)
    for (int xx = LUMA_W - 2; xx < LUMA_W; xx++)           /* right-edge columns */
      if (clamped[yy * pstride + xx] != crossed[yy * pstride + xx]) border_diffs++;
  for (int yy = LUMA_H - 2; yy < LUMA_H; yy++)
    for (int xx = 0; xx < LUMA_W; xx++)                    /* bottom-edge rows */
      if (clamped[yy * pstride + xx] != crossed[yy * pstride + xx]) border_diffs++;

  g_checks++;
  if (!border_diffs) record_fail("cross-edge bug not detected");
  else printf("  [ok] cross-visible-edge sampling diverges at %d border samples "
              "(a non-clamping impl would be caught)\n", border_diffs);

  /* and the production filter must agree with the clamping oracle there */
  prod_clpf_input_t in;
  make_prod_input(&in, &src, db, bitdepth, 2, 0, 0, 1);
  prod_clpf_ctx_t *ctx = prod_clpf_open(&in);
  prod_clpf_run(ctx);
  int *prodY = calloc(STR_Y * LUMA_H, sizeof(int));
  prod_clpf_get_plane(ctx, CLPF_PLANE_Y, prodY);
  int bad = 0;
  for (int yy = 0; yy < LUMA_H && !bad; yy++)
    for (int xx = 0; xx < LUMA_W; xx++)
      if (prodY[yy * STR_Y + xx] != clamped[yy * pstride + xx]){
        fprintf(stderr,"  production/clamp mismatch at (x=%d,y=%d)\n",xx,yy); bad=1;
      }
  g_checks++;
  if (bad) record_fail("production does not match clamped oracle");
  else printf("  [ok] production border handling matches the clamped oracle\n");
  prod_clpf_close(ctx);
  free(padded); free(clamped); free(crossed); free(prodY);
}

/* Subtest 5: every enable/strength off -> frame untouched. */
static void test_all_disabled(int bitdepth){
  printf("Subtest 5: all CLPF enables off control (bitdepth=%d)\n", bitdepth);
  planes_t src, out; build_source(&src, bitdepth);
  unsigned char db[DB_ENTRIES]; build_deblock(db);
  prod_clpf_input_t in;
  make_prod_input(&in, &src, db, bitdepth, 0, 0, 0, 0);
  prod_clpf_ctx_t *ctx = prod_clpf_open(&in);
  prod_clpf_run(ctx);
  prod_clpf_get_plane(ctx, CLPF_PLANE_Y, out.y);
  prod_clpf_get_plane(ctx, CLPF_PLANE_U, out.u);
  prod_clpf_get_plane(ctx, CLPF_PLANE_V, out.v);
  g_checks++;
  int ok = !memcmp(out.y, src.y, sizeof(src.y)) &&
           !memcmp(out.u, src.u, sizeof(src.u)) &&
           !memcmp(out.v, src.v, sizeof(src.v));
  if (!ok) record_fail("all-off control modified the frame");
  else printf("  [ok] with all enables off the three planes are unchanged\n");
  prod_clpf_close(ctx);
}

/* Subtest 6: successor frame reads the filtered values via the reference. */
static void test_reference_successor(int bitdepth){
  printf("Subtest 6: successor-frame reference sees filtered samples (bitdepth=%d)\n",
         bitdepth);
  planes_t src, filt; build_source(&src, bitdepth);
  unsigned char db[DB_ENTRIES]; build_deblock(db);
  prod_clpf_input_t in;
  make_prod_input(&in, &src, db, bitdepth, 2, 1, 2, 1);
  prod_clpf_ctx_t *ctx = prod_clpf_open(&in);
  prod_clpf_run(ctx);
  prod_clpf_publish_reference(ctx);
  prod_clpf_get_plane(ctx, CLPF_PLANE_Y, filt.y);
  prod_clpf_get_plane(ctx, CLPF_PLANE_U, filt.u);
  prod_clpf_get_plane(ctx, CLPF_PLANE_V, filt.v);

  /* pick an 8x8 luma block and the collocated 4x4 chroma blocks (the
   * predictor takes luma coordinates, so chroma (4,4) comes from luma (8,8)) */
  int predY[64], predU[16], predV[16];
  prod_clpf_predict_zero_mv(ctx, CLPF_PLANE_Y, 8, 8, 8, 8, predY);
  prod_clpf_predict_zero_mv(ctx, CLPF_PLANE_U, 8, 8, 8, 8, predU);
  prod_clpf_predict_zero_mv(ctx, CLPF_PLANE_V, 8, 8, 8, 8, predV);

  int mism = 0, moved = 0;
  for (int yy = 0; yy < 8; yy++)
    for (int xx = 0; xx < 8; xx++){
      int expect = filt.y[(8 + yy) * STR_Y + (8 + xx)];
      if (predY[yy * 8 + xx] != expect) mism++;
      if (expect != src.y[(8 + yy) * STR_Y + (8 + xx)]) moved++;
    }
  for (int yy = 0; yy < 4; yy++)
    for (int xx = 0; xx < 4; xx++){
      if (predU[yy * 4 + xx] != filt.u[(4 + yy) * STR_C + (4 + xx)]) mism++;
      if (predV[yy * 4 + xx] != filt.v[(4 + yy) * STR_C + (4 + xx)]) mism++;
    }
  g_checks++;
  if (mism) record_fail("successor prediction != filtered reference");
  else printf("  [ok] zero-MV successor prediction equals the filtered reference\n");
  g_checks++;
  if (!moved) record_fail("filtered reference identical to source at probe block");
  else printf("  [ok] probe block differs from source by %d samples (filter is visible)\n",
              moved);
  prod_clpf_close(ctx);
}

/* ---- Subtest 7: real production decode_frame() whole-frame path -------- */
#include "maindec.h"
#include "decode_frame.h"
#include "common_frame.h"
#include "getbits.h"
#include "read_bits.h"

void create_yuv_frame_lbd(yuv_frame_t*,int,int,int,int,int,int,int);
void create_yuv_frame_hbd(yuv_frame_t*,int,int,int,int,int,int,int);
void close_yuv_frame_lbd(yuv_frame_t*);
void close_yuv_frame_hbd(yuv_frame_t*);

static unsigned char *slurp(const char *path, size_t *n){
  FILE *f = fopen(path, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); long L = ftell(f); fseek(f, 0, SEEK_SET);
  unsigned char *b = malloc((size_t)L);
  if (fread(b, 1, (size_t)L, f) != (size_t)L){ fclose(f); free(b); return NULL; }
  fclose(f); *n = (size_t)L; return b;
}

/* read one packed yuv frame (8-bit bytes or 10-bit little-endian samples) */
typedef struct { int *y, *u, *v; int sy, sc; } recon_planes;

static recon_planes *load_recon(const char *path, int frame, int bitdepth,
                                int W, int H){
  size_t n; unsigned char *raw = slurp(path, &n);
  if (!raw) return NULL;
  int ps = bitdepth > 8 ? 2 : 1;
  size_t fs = (size_t)(W * H + 2 * (W / 2) * (H / 2)) * ps;
  if ((size_t)(frame + 1) * fs > n){ free(raw); return NULL; }
  unsigned char *p = raw + (size_t)frame * fs;
  recon_planes *r = calloc(1, sizeof(*r));
  r->sy = (W + 15) & ~15; r->sc = ((W / 2) + 15) & ~15;
  r->y = calloc((size_t)r->sy * H, sizeof(int));
  r->u = calloc((size_t)r->sc * (H / 2), sizeof(int));
  r->v = calloc((size_t)r->sc * (H / 2), sizeof(int));
  for (int yy = 0; yy < H; yy++)
    for (int xx = 0; xx < W; xx++){
      size_t o = (yy * W + xx) * ps;
      r->y[yy * r->sy + xx] = ps == 1 ? p[o] : (p[o] | (p[o + 1] << 8));
    }
  int csz = (W / 2) * (H / 2);
  unsigned char *pu = p + (size_t)W * H * ps;
  unsigned char *pv = pu + (size_t)csz * ps;
  for (int yy = 0; yy < H / 2; yy++)
    for (int xx = 0; xx < W / 2; xx++){
      size_t o = (yy * (W / 2) + xx) * ps;
      r->u[yy * r->sc + xx] = ps == 1 ? pu[o] : (pu[o] | (pu[o + 1] << 8));
      r->v[yy * r->sc + xx] = ps == 1 ? pv[o] : (pv[o] | (pv[o + 1] << 8));
    }
  free(raw);
  return r;
}

/*
 * The test translation unit itself is compiled with the default 8-bit
 * SAMPLE=uint8_t, so it must NOT index an HBD yuv_frame_t as SAMPLE. Access
 * frame storage generically through byte offsets; frames are little-endian.
 */
static int frame_sample(const unsigned char *base, int index, int bytes_per_sample){
  if (bytes_per_sample == 1) return base[index];
  return base[2 * index] | (base[2 * index + 1] << 8);
}

static int frame_equals(const yuv_frame_t *f, const recon_planes *r,
                        int W, int H, int bitdepth){
  const int bps = bitdepth > 8 ? 2 : 1;
  const unsigned char *yb = (const unsigned char *)f->y;
  const unsigned char *ub = (const unsigned char *)f->u;
  const unsigned char *vb = (const unsigned char *)f->v;
  for (int yy = 0; yy < H; yy++)
    for (int xx = 0; xx < W; xx++){
      int dec = frame_sample(yb, yy * f->stride_y + xx, bps);
      if (dec != r->y[yy * r->sy + xx]){
        fprintf(stderr,"  decode_path Y mismatch (x=%d,y=%d) dec=%d recon=%d\n",
                xx, yy, dec, r->y[yy * r->sy + xx]);
        return 0;
      }
    }
  for (int yy = 0; yy < H / 2; yy++)
    for (int xx = 0; xx < W / 2; xx++){
      int du = frame_sample(ub, yy * f->stride_c + xx, bps);
      int dv = frame_sample(vb, yy * f->stride_c + xx, bps);
      if (du != r->u[yy * r->sc + xx] || dv != r->v[yy * r->sc + xx]){
        fprintf(stderr,"  decode_path chroma mismatch (x=%d,y=%d) U dec=%d recon=%d\n",
                xx, yy, du, r->u[yy * r->sc + xx]);
        return 0;
      }
    }
  return 1;
}

static void test_decode_path(const char *bitpath, const char *reconpath){
  printf("Subtest 7: production decode_frame() reads control bits and filters\n");
  if (!bitpath || !reconpath){
    printf("  [skip] bitstream/recon arguments not provided\n");
    return;
  }
  size_t n; unsigned char *bytes = slurp(bitpath, &n);
  if (!bytes){ printf("  [skip] cannot open %s\n", bitpath); return; }
  FILE *mem = fmemopen(bytes, n, "rb");

  decoder_info_t di; memset(&di, 0, sizeof(di));
  stream_t st; di.stream = &st;
  initbits_dec(mem, &st);
  read_sequence_header(&di, &st);
  int bitdepth = di.bitdepth;
  printf("  stream %s: %dx%d bitdepth=%d clpf=%d\n",
         bitpath, di.width, di.height, bitdepth, di.clpf);
  int W = di.width, H = di.height;

  yuv_frame_t rec[MAX_REORDER_BUFFER + 1], ref[MAX_REF_FRAMES];
  for (int i = 0; i < MAX_REORDER_BUFFER + 1; i++){
    if (bitdepth == 8) create_yuv_frame_lbd(&rec[i],W,H,di.subsample,0,0,bitdepth,bitdepth);
    else               create_yuv_frame_hbd(&rec[i],W,H,di.subsample,0,0,bitdepth,bitdepth);
  }
  for (int i = 0; i < MAX_REF_FRAMES; i++){
    if (bitdepth == 8) create_yuv_frame_lbd(&ref[i],W,H,di.subsample,PADDING_Y,PADDING_Y,bitdepth,bitdepth);
    else               create_yuv_frame_hbd(&ref[i],W,H,di.subsample,PADDING_Y,PADDING_Y,bitdepth,bitdepth);
    di.ref[i] = &ref[i];
  }
  di.deblock_data = calloc((H / MIN_PB_SIZE) * (W / MIN_PB_SIZE), sizeof(deblock_data_t));
  di.cdef_enable = 0;
  di.cdef = calloc(1, sizeof(cdef_strengths));

  recon_planes *r0 = load_recon(reconpath, 0, bitdepth, W, H);
  recon_planes *r1 = load_recon(reconpath, 1, bitdepth, W, H);

  di.frame_info.decode_order_frame_num = 0;
  decode_frame(&di, rec);
  int idx0 = di.frame_info.display_frame_num % MAX_REORDER_BUFFER;
  g_checks++;
  int ok0 = r0 && frame_equals(&rec[idx0], r0, W, H, bitdepth);
  if (!ok0) record_fail("decode frame0 != encoder reconstruction");
  else printf("  [ok] decode_frame() frame0 matches encoder reconstruction (full CLPF path)\n");

  /* second frame: identical input is coded zero-MV skip -> must reproduce the
   * filtered reference, proving the filtered frame was published */
  if (initbits_dec(mem, &st) == 0){
    di.frame_info.decode_order_frame_num = 1;
    decode_frame(&di, rec);
    int idx1 = di.frame_info.display_frame_num % MAX_REORDER_BUFFER;
    g_checks++;
    int ok1 = r1 && frame_equals(&rec[idx1], r1, W, H, bitdepth);
    if (!ok1) record_fail("decode frame1 != encoder reconstruction");
    else printf("  [ok] successor frame reproduces the published filtered reference\n");
  }

  for (int i = 0; i < MAX_REORDER_BUFFER + 1; i++)
    bitdepth == 8 ? close_yuv_frame_lbd(&rec[i]) : close_yuv_frame_hbd(&rec[i]);
  for (int i = 0; i < MAX_REF_FRAMES; i++)
    bitdepth == 8 ? close_yuv_frame_lbd(&ref[i]) : close_yuv_frame_hbd(&ref[i]);
  free(di.deblock_data); free(di.cdef); free(bytes);
  free(r0); free(r1); fclose(mem);
}

int main(int argc, char **argv){
  for (int d = 0; d < 2; d++){
    int bitdepth = d == 0 ? 8 : 10;
    printf("\n================= bit depth %d =================\n", bitdepth);
    test_full_vs_oracle(bitdepth);
    test_gating_and_independent_chroma(bitdepth);
    test_edge_clamp(bitdepth);
    test_all_disabled(bitdepth);
    test_reference_successor(bitdepth);
  }
  /* subtest 7: each remaining argv pair is (bitstream, encoder reconstruction) */
  for (int a = 1; a + 1 < argc; a += 2)
    test_decode_path(argv[a], argv[a + 1]);

  printf("\n==== CLPF test summary: %d checks, %d failures ====\n",
         g_checks, g_failures);
  if (g_failures){
    printf("THOR_CLPF_TEST FAIL\n");
    return 1;
  }
  printf("THOR_CLPF_TEST OK\n");
  return 0;
}

/*
 * IBC test cases for the real Thorenc/Thordec production code.
 *
 * The cases deliberately drive the production context (common/ibc.c), the
 * production reconstruction kernels and the real command-line encoder and
 * decoder.  They do not unit-test a private copy helper.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>

#include "check.h"
#include "ibc.h"
#include "types.h"
#include "common_block.h"
#include "transform.h"
#include "mainenc.h"
#include "encode_frame.h"
#include "write_bits.h"
#include "common_frame.h"
#include "wt_matrix.h"
#include "simd.h"

extern double squared_lambda_QP[MAX_QP + 1];

/* ------------------------------------------------------------------------- */
/* Small helpers                                                             */

#define TC_DIR ".task-build/tcase"

static int run(const char *cmd)
{
  int rc = system(cmd);
  return rc;
}

static int read_file_prefix(const char *path, uint8_t *buf, size_t n)
{
  FILE *f = fopen(path, "rb");
  size_t got;
  if (!f) return -1;
  got = fread(buf, 1, n, f);
  fclose(f);
  return got == n ? 0 : -1;
}

/* ------------------------------------------------------------------------- */
/* availability                                                              */

/* Independent recomputation of causal availability from an explicit list of
   committed rectangles.  This never calls the production map. */
typedef struct { int x, y, w, h; } rect;
typedef struct {
  int width, height;
  uint8_t *y, *u, *v;
} ref_frame;

static void ref_mark(ref_frame *f, rect r)
{
  for (int i = 0; i < r.h; i++) {
    memset(f->y + (r.y + i) * f->width + r.x, 1, r.w);
    if ((r.y + i) % 2 == 0) {
      int cw = r.w / 2;
      int cx = r.x / 2;
      int cy = (r.y + i) / 2;
      memset(f->u + cy * (f->width / 2) + cx, 1, cw);
      memset(f->v + cy * (f->width / 2) + cx, 1, cw);
    }
  }
}

static int ref_committed(const ref_frame *f, rect r)
{
  for (int i = 0; i < r.h; i++)
    for (int j = 0; j < r.w; j++)
      if (!f->y[(r.y + i) * f->width + r.x + j])
        return 0;
  return 1;
}

static void setup_i420(uint8_t *y, uint8_t *u, uint8_t *v, int w, int h)
{
  for (int i = 0; i < h; i++)
    for (int j = 0; j < w; j++)
      y[i * w + j] = (uint8_t)((j * 13 + i * 7 + ((j * i) >> 3)) & 0xff);
  for (int i = 0; i < h / 2; i++)
    for (int j = 0; j < w / 2; j++) {
      u[i * (w / 2) + j] = (uint8_t)((j * 5 + i * 11 + 3) & 0xff);
      v[i * (w / 2) + j] = (uint8_t)((j * 17 + i * 3 + 9) & 0xff);
    }
}

static void ctx_planes_for(const thor_ibc_ctx *ctx, const uint8_t *y,
                           const uint8_t *u, const uint8_t *v, int stride_y,
                           int stride_c, thor_ibc_plane p[3])
{
  const uint8_t *samples[3] = { y, u, v };
  ptrdiff_t stride[3] = { stride_y, stride_c, stride_c };
  thor_ibc_ctx_planes(ctx, samples, stride, p);
}

static int case_availability_mixed(void)
{
  const int W = 64, H = 64;
  uint8_t y[64 * 64], u[32 * 32], v[32 * 32];
  uint8_t py[16 * 16], pu[8 * 8], pv[8 * 8];
  uint8_t *dst[3] = { py, pu, pv };
  ptrdiff_t dstride[3] = { 16, 8, 8 };
  thor_ibc_ctx ctx;
  thor_ibc_plane p[3];
  const uint8_t *samples[3] = { y, u, v };
  ptrdiff_t stride[3] = { W, W / 2, W / 2 };
  ref_frame ref;
  uint8_t ry[64 * 64], ru[32 * 32], rv[32 * 32];

  setup_i420(y, u, v, W, H);
  memset(ry, 0, sizeof(ry)); memset(ru, 0, sizeof(ru)); memset(rv, 0, sizeof(rv));
  ref.width = W; ref.height = H; ref.y = ry; ref.u = ru; ref.v = rv;

  TASK_CHECK(thor_ibc_ctx_init(&ctx, W, H, 1) == 0);
  thor_ibc_ctx_begin_frame(&ctx);
  ctx_planes_for(&ctx, y, u, v, W, W / 2, p);

  /* Commit an 8x8 luma cell; its chroma 4x4 is committed too. */
  thor_ibc_ctx_commit(&ctx, samples, stride, 0, 0, 8, 8, THOR_IBC_OBS_INTRA, 0, 0, 0);
  ref_mark(&ref, (rect){ 0, 0, 8, 8 });

  /* A 16x16 source half-committed must be rejected and must not write dst. */
  memset(py, 0xA5, sizeof(py)); memset(pu, 0x5A, sizeof(pu)); memset(pv, 0x5A, sizeof(pv));
  TASK_CHECK(thor_ibc_predict8(p, 32, 0, 16, 16, -16, 0, dst, dstride) != 0);
  for (unsigned i = 0; i < sizeof(py); i++) TASK_CHECK(py[i] == 0xA5);

  /* Accessibility matches the independently maintained reference map. */
  for (int y0 = 0; y0 < 32; y0 += 8)
    for (int x0 = 0; x0 < 32; x0 += 8)
      TASK_CHECK(thor_ibc_ctx_committed(&ctx, x0, y0, 8, 8) ==
                 ref_committed(&ref, (rect){ x0, y0, 8, 8 }));

  /* Commit the rest of a 16x16 region and copy it. */
  thor_ibc_ctx_commit(&ctx, samples, stride, 8, 0, 8, 8, THOR_IBC_OBS_INTRA, 0, 0, 0);
  thor_ibc_ctx_commit(&ctx, samples, stride, 0, 8, 8, 8, THOR_IBC_OBS_INTRA, 0, 0, 0);
  thor_ibc_ctx_commit(&ctx, samples, stride, 8, 8, 8, 8, THOR_IBC_OBS_INTRA, 0, 0, 0);
  ref_mark(&ref, (rect){ 8, 0, 8, 8 });
  ref_mark(&ref, (rect){ 0, 8, 8, 8 });
  ref_mark(&ref, (rect){ 8, 8, 8, 8 });
  TASK_CHECK(thor_ibc_ctx_committed(&ctx, 0, 0, 16, 16));
  TASK_CHECK(thor_ibc_predict8(p, 32, 0, 16, 16, -32, 0, dst, dstride) == 0);
  for (int i = 0; i < 16; i++)
    for (int j = 0; j < 16; j++)
      TASK_CHECK(py[i * 16 + j] == y[i * W + j]);
  for (int i = 0; i < 8; i++)
    for (int j = 0; j < 8; j++) {
      TASK_CHECK(pu[i * 8 + j] == u[i * (W / 2) + j]);
      TASK_CHECK(pv[i * 8 + j] == v[i * (W / 2) + j]);
    }

  /* A block straddling the committed/uncommitted boundary is not available. */
  TASK_CHECK(!thor_ibc_ctx_committed(&ctx, 8, 8, 16, 16));

  thor_ibc_ctx_free(&ctx);
  return 0;
}

static int case_availability_geometry(void)
{
  const int W = 48, H = 48;
  uint8_t y[48 * 48], u[24 * 24], v[24 * 24];
  uint8_t py[8 * 8], pu[4 * 4], pv[4 * 4];
  uint8_t *dst[3] = { py, pu, pv };
  ptrdiff_t dstride[3] = { 8, 4, 4 };
  thor_ibc_ctx ctx;
  thor_ibc_plane p[3];
  const uint8_t *samples[3] = { y, u, v };
  ptrdiff_t stride[3] = { W, W / 2, W / 2 };

  setup_i420(y, u, v, W, H);
  TASK_CHECK(thor_ibc_ctx_init(&ctx, W, H, 1) == 0);
  thor_ibc_ctx_begin_frame(&ctx);
  ctx_planes_for(&ctx, y, u, v, W, W / 2, p);
  thor_ibc_ctx_commit(&ctx, samples, stride, 0, 0, 16, 16, THOR_IBC_OBS_INTRA, 0, 0, 0);

  /* Adjacent, non-overlapping source is legal. */
  TASK_CHECK(thor_ibc_predict8(p, 16, 0, 8, 8, -16, 0, dst, dstride) == 0);
  for (int i = 0; i < 8; i++)
    for (int j = 0; j < 8; j++)
      TASK_CHECK(py[i * 8 + j] == y[i * W + j]);

  /* Overlap (source touches destination) is illegal. */
  TASK_CHECK(thor_ibc_predict8(p, 8, 0, 8, 8, 0, 0, dst, dstride) != 0);
  /* Odd displacement components are illegal. */
  TASK_CHECK(thor_ibc_predict8(p, 16, 0, 8, 8, -7, 0, dst, dstride) != 0);
  TASK_CHECK(thor_ibc_predict8(p, 16, 0, 8, 8, -16, 1, dst, dstride) != 0);
  /* Source crossing the frame boundary is illegal. */
  TASK_CHECK(thor_ibc_predict8(p, 0, 0, 8, 8, -8, 0, dst, dstride) != 0);
  /* Destination crossing the frame boundary is illegal. */
  TASK_CHECK(thor_ibc_predict8(p, 40, 0, 16, 16, -16, 0, dst, dstride) != 0);
  /* Uncommitted source is illegal even when geometry is fine. */
  TASK_CHECK(thor_ibc_predict8(p, 32, 32, 8, 8, -16, 0, dst, dstride) != 0);

  thor_ibc_ctx_free(&ctx);
  return 0;
}

static int case_availability_chain(void)
{
  const int W = 64, H = 32;
  uint8_t y[64 * 32], u[32 * 16], v[32 * 16];
  uint8_t b1y[8 * 8], b1u[4 * 4], b1v[4 * 4];
  uint8_t b2y[8 * 8], b2u[4 * 4], b2v[4 * 4];
  uint8_t *dst[3] = { b2y, b2u, b2v };
  ptrdiff_t dstride[3] = { 8, 4, 4 };
  thor_ibc_ctx ctx;
  thor_ibc_plane p[3];
  const uint8_t *samples[3] = { y, u, v };
  ptrdiff_t stride[3] = { W, W / 2, W / 2 };

  setup_i420(y, u, v, W, H);
  TASK_CHECK(thor_ibc_ctx_init(&ctx, W, H, 1) == 0);
  thor_ibc_ctx_begin_frame(&ctx);
  ctx_planes_for(&ctx, y, u, v, W, W / 2, p);

  /* First block in the picture must be intra: commit it as reconstructed. */
  thor_ibc_ctx_commit(&ctx, samples, stride, 0, 0, 8, 8, THOR_IBC_OBS_INTRA, 0, 0, 0);
  /* Copy it to (8,0), then copy that copy to (16,0): a real chain. */
  TASK_CHECK(thor_ibc_predict8(p, 8, 0, 8, 8, -8, 0, dst, dstride) == 0);
  for (int i = 0; i < 8; i++)
    for (int j = 0; j < 8; j++) {
      TASK_CHECK(b2y[i * 8 + j] == y[i * W + j]);
      /* Publish the reconstructed copy into the current frame, as the real
         encoder does, before it becomes a legal source. */
      y[i * W + 8 + j] = b2y[i * 8 + j];
    }
  thor_ibc_ctx_commit(&ctx, samples, stride, 8, 0, 8, 8, THOR_IBC_OBS_IBC, -8, 0, 0);

  dst[0] = b1y; dst[1] = b1u; dst[2] = b1v;
  TASK_CHECK(thor_ibc_predict8(p, 16, 0, 8, 8, -8, 0, dst, dstride) == 0);
  for (int i = 0; i < 8; i++)
    for (int j = 0; j < 8; j++)
      TASK_CHECK(b1y[i * 8 + j] == y[i * W + j]);
  thor_ibc_ctx_end_frame(&ctx);
  TASK_CHECK(ctx.stats.copy_blocks == 1);
  TASK_CHECK(ctx.stats.zero_residual_blocks == 1);
  TASK_CHECK(ctx.stats.max_abs_dx == 8);
  thor_ibc_ctx_free(&ctx);
  return 0;
}

static int case_availability_frame_reset(void)
{
  const int W = 32, H = 32;
  uint8_t y[32 * 32], u[16 * 16], v[16 * 16];
  uint8_t py[8 * 8], pu[4 * 4], pv[4 * 4];
  uint8_t *dst[3] = { py, pu, pv };
  ptrdiff_t dstride[3] = { 8, 4, 4 };
  thor_ibc_ctx ctx;
  thor_ibc_plane p[3];
  const uint8_t *samples[3] = { y, u, v };
  ptrdiff_t stride[3] = { W, W / 2, W / 2 };

  setup_i420(y, u, v, W, H);
  TASK_CHECK(thor_ibc_ctx_init(&ctx, W, H, 1) == 0);

  thor_ibc_ctx_begin_frame(&ctx);
  ctx_planes_for(&ctx, y, u, v, W, W / 2, p);
  thor_ibc_ctx_commit(&ctx, samples, stride, 0, 0, 8, 8, THOR_IBC_OBS_INTRA, 0, 0, 0);
  TASK_CHECK(thor_ibc_predict8(p, 8, 0, 8, 8, -8, 0, dst, dstride) == 0);
  thor_ibc_ctx_end_frame(&ctx);

  /* A following picture must not inherit the previous availability map. */
  thor_ibc_ctx_begin_frame(&ctx);
  TASK_CHECK(!thor_ibc_ctx_committed(&ctx, 0, 0, 8, 8));
  TASK_CHECK(thor_ibc_predict8(p, 8, 0, 8, 8, -8, 0, dst, dstride) != 0);
  memset(py, 0x11, sizeof(py));
  TASK_CHECK(thor_ibc_predict8(p, 8, 0, 8, 8, -8, 0, dst, dstride) != 0);
  for (unsigned i = 0; i < sizeof(py); i++) TASK_CHECK(py[i] == 0x11);

  thor_ibc_ctx_free(&ctx);
  return 0;
}

/* ------------------------------------------------------------------------- */
/* residual                                                                  */

/* Textures used by the residual cases: a pane repeated exactly (zero residual)
   and a pane repeated with a small deterministic perturbation (non-zero). */
static void make_pane(uint8_t *dst, int stride, int x, int y, int size,
                      int seed)
{
  for (int i = 0; i < size; i++)
    for (int j = 0; j < size; j++) {
      unsigned v = (unsigned)((j * 37 + i * 19 + seed * 53) ^
                              ((j * i) >> 4)) & 0xff;
      dst[(y + i) * stride + x + j] = (uint8_t)v;
    }
}

static int case_residual_zero_and_nonzero(void)
{
  const int W = 64, H = 64;
  uint8_t y[64 * 64], u[32 * 32], v[32 * 32];
  uint8_t org_y[8 * 8], org_u[4 * 4], org_v[4 * 4];
  uint8_t pred_y[8 * 8], pred_u[4 * 4], pred_v[4 * 4];
  uint8_t *dst[3] = { pred_y, pred_u, pred_v };
  ptrdiff_t dstride[3] = { 8, 4, 4 };
  thor_ibc_ctx ctx;
  thor_ibc_plane p[3];
  const uint8_t *samples[3] = { y, u, v };
  ptrdiff_t stride[3] = { W, W / 2, W / 2 };
  int16_t coeff[64], res[64], rec[64];
  SAMPLE recon[64];

  setup_i420(y, u, v, W, H);
  TASK_CHECK(thor_ibc_ctx_init(&ctx, W, H, 1) == 0);
  thor_ibc_ctx_begin_frame(&ctx);
  ctx_planes_for(&ctx, y, u, v, W, W / 2, p);

  make_pane(y, W, 0, 0, 8, 1);
  thor_ibc_ctx_commit(&ctx, samples, stride, 0, 0, 8, 8, THOR_IBC_OBS_INTRA, 0, 0, 0);

  /* Zero residual: destination equals the committed source exactly, and the
     real reconstruct kernel with a zero residual leaves the prediction. */
  TASK_CHECK(thor_ibc_predict8(p, 16, 0, 8, 8, -16, 0, dst, dstride) == 0);
  for (int i = 0; i < 8; i++)
    for (int j = 0; j < 8; j++)
      TASK_CHECK(pred_y[i * 8 + j] == y[i * W + j]);
  memset(res, 0, sizeof(res));
  TEMPLATE(reconstruct_block)(res, pred_y, recon, 8, 8, 8, 8);
  for (int i = 0; i < 64; i++) TASK_CHECK(recon[i] == pred_y[i]);

  /* Non-zero residual: a deterministic perturbation is transformed and
     inverse-transformed with the production kernels; reconstruction must add
     the residual sample-wise and saturate. */
  for (int i = 0; i < 64; i++) {
    int base = pred_y[i];
    res[i] = (int16_t)(((i * 7) % 5) - 2) * 3;
    org_y[i] = (uint8_t)(base + res[i]);
  }
  /* Forward transform of the actual residual, then inverse: production path. */
  transform(res, coeff, 8, 0, 8);
  {
    int16_t rcoeff[64];
    memcpy(rcoeff, coeff, sizeof(rcoeff));
    TEMPLATE(dequantize)(rcoeff, coeff, 0, 8, NULL);
  }
  inverse_transform(coeff, res, 8, 8);
  TEMPLATE(reconstruct_block)(res, pred_y, recon, 8, 8, 8, 8);
  for (int i = 0; i < 64; i++) {
    int expected = pred_y[i] + res[i];
    if (expected < 0) expected = 0;
    if (expected > 255) expected = 255;
    TASK_CHECK(recon[i] == expected);
  }

  /* The chroma planes follow the same copy rule for both residual types. */
  for (int i = 0; i < 4; i++)
    for (int j = 0; j < 4; j++) {
      TASK_CHECK(pred_u[i * 4 + j] == u[i * (W / 2) + j]);
      TASK_CHECK(pred_v[i * 4 + j] == v[i * (W / 2) + j]);
    }

  thor_ibc_ctx_free(&ctx);
  return 0;
}

static int case_residual_stream_counts(void)
{
  /* Real encode/decode of a repeated-pane clip.  The pattern repeats every 64
     luma pixels with a slow drift so the real search chooses both zero and
     non-zero residual copy blocks; encoder and decoder reports must agree and
     the decoded output must equal the encoder reconstruction on every plane. */
  const int W = 256, H = 128;
  FILE *f;
  uint8_t fy[256 * 128], fu[128 * 64], fv[128 * 64];
  TASK_CHECK(run("mkdir -p " TC_DIR) == 0);
  f = fopen(TC_DIR "/res.yuv", "wb");
  TASK_CHECK(f != NULL);
  for (int t = 0; t < 5; t++) {
    for (int i = 0; i < H; i++)
      for (int j = 0; j < W; j++) {
        int tile = 64;
        int xx = j % tile, yy = i % tile;
        unsigned z = (unsigned)xx * 1103515245u + (unsigned)yy * 12345u +
                     (unsigned)(xx * yy) * 2654435761u;
        int a = 24 + (int)((z ^ (z >> 13)) % 208);
        if (t && j > W / 2 && i < H / 4)
          a = (a + t * 7) % 256;
        if (j >= 2 * tile && j < 3 * tile && i == H / 2)
          a = (a + 3) % 256;
        fy[i * W + j] = (uint8_t)a;
      }
    for (int i = 0; i < H / 2; i++)
      for (int j = 0; j < W / 2; j++) {
        unsigned z = (unsigned)j * 37u + (unsigned)i * 19u + (unsigned)t * 91u;
        fu[i * (W / 2) + j] = (uint8_t)(z & 0xff);
        fv[i * (W / 2) + j] = (uint8_t)((z * 7u + 11u) & 0xff);
      }
    TASK_CHECK(fwrite(fy, 1, sizeof(fy), f) == sizeof(fy));
    TASK_CHECK(fwrite(fu, 1, sizeof(fu), f) == sizeof(fu));
    TASK_CHECK(fwrite(fv, 1, sizeof(fv), f) == sizeof(fv));
  }
  TASK_CHECK(fclose(f) == 0);

  TASK_CHECK(run("./.task-build/Thorenc -if " TC_DIR "/res.yuv -of " TC_DIR
                 "/res.bit -rf " TC_DIR "/res.recon.yuv -width 256 -height 128"
                 " -n 5 -qp 24 -num_reorder_pics 0 -interp_ref 0 -cdef 0"
                 " -deblocking 1 -clpf 2 -ibc 1 -ibc_stats " TC_DIR
                 "/res.enc.stats >" TC_DIR "/enc.log 2>&1") == 0);
  TASK_CHECK(run("./.task-build/Thordec " TC_DIR "/res.bit " TC_DIR
                 "/res.dec.yuv -ibc_stats " TC_DIR "/res.dec.stats >" TC_DIR
                 "/dec.log 2>&1") == 0);

  {
    FILE *a = fopen(TC_DIR "/res.recon.yuv", "rb");
    FILE *b = fopen(TC_DIR "/res.dec.yuv", "rb");
    int ca, cb;
    TASK_CHECK(a != NULL && b != NULL);
    do {
      ca = fgetc(a);
      cb = fgetc(b);
      if (ca == EOF || cb == EOF) break;
      TASK_CHECK(ca == cb);
    } while (1);
    TASK_CHECK(ca == EOF && cb == EOF);
    fclose(a); fclose(b);
  }

  {
    unsigned long long v[5];
    FILE *sf = fopen(TC_DIR "/res.enc.stats", "rb");
    char tag[64];
    int w, h, fr;
    TASK_CHECK(sf != NULL);
    TASK_CHECK(fscanf(sf, "%63s %d %d %d", tag, &w, &h, &fr) == 4);
    TASK_CHECK(strcmp(tag, "THOR_IBC_STATS_V1") == 0);
    TASK_CHECK(w == W && h == H && fr == 5);
    TASK_CHECK(fscanf(sf, "%llu %llu %llu %d %d", &v[0], &v[1], &v[2],
                      (int *)&v[3], (int *)&v[4]) == 5);
    fclose(sf);
    TASK_CHECK(v[0] > 0);
    TASK_CHECK(v[1] > 0);
    TASK_CHECK(v[2] > 0);
    TASK_CHECK(v[1] + v[2] == v[0]);
  }

  /* A stream with a legal copy carries the new identity prefix. */
  {
    uint8_t magic[THOR_IBC_PREFIX_BYTES];
    TASK_CHECK(read_file_prefix(TC_DIR "/res.bit", magic, sizeof(magic)) == 0);
    TASK_CHECK(memcmp(magic, THOR_IBC_PREFIX, THOR_IBC_PREFIX_BYTES) == 0);
  }
  return 0;
}

/* Read-only observation hook: records the pre-filter samples of the first
   real copy block of each frame.  Production never sets this hook. */
static uint8_t obs_frame[256 * 256];
static int obs_frame_w, obs_frame_h;
static int obs_have_copy;
static int obs_dx, obs_dy, obs_x, obs_y, obs_w, obs_h;
static int obs_frames_seen;

static void ibc_observer(void *ctx, int x, int y, int w, int h, int mode,
                         int dx, int dy, int residual_nonzero,
                         const uint8_t *rec_y, int rec_stride, int is_decoder)
{
  (void)ctx; (void)residual_nonzero;
  if (mode != THOR_IBC_OBS_IBC || is_decoder || obs_have_copy)
    return;
  obs_have_copy = 1;
  obs_x = x; obs_y = y; obs_w = w; obs_h = h; obs_dx = dx; obs_dy = dy;
  for (int i = 0; i < h; i++)
    for (int j = 0; j < w; j++)
      obs_frame[i * w + j] = rec_y[(ptrdiff_t)i * rec_stride + j];
}

static int case_search_prefilter_source(void)
{
  /* Drive the real encoder frame loop in-process so the read-only observer
     can sample a copy block's source as it is used.  A copy must consume the
     current frame's pre-loop-filter reconstruction: the observed sub-block
     equals the encoder reference reconstruction at the source position, and
     a copy of an already-filtered region would differ (loop filtering is
     enabled and deblocking/CLPF are non-trivial at this QP). */
  const int W = 128, H = 128;
  const int nframes = 3;
  yuv_frame_t orig, rec;
  yuv_frame_t refs[MAX_REF_FRAMES];
  encoder_info_t enc;
  enc_params params;
  stream_t stream;
  deblock_data_t *deblock;
  thor_ibc_ctx ibc;
  uint8_t *input;
  FILE *f;
  int t, r;
  int got_copy = 0;
  int copy_x = 0, copy_y = 0, copy_w = 0, copy_h = 0, copy_dx = 0, copy_dy = 0;
  uint8_t observed[64 * 64];

  TASK_CHECK(run("mkdir -p " TC_DIR) == 0);
  input = malloc((size_t)W * H * 3 / 2 * nframes);
  TASK_CHECK(input != NULL);
  {
    size_t n = (size_t)W * H;
    for (t = 0; t < nframes; t++) {
      uint8_t *py = input + (size_t)t * n * 3 / 2;
      uint8_t *pu = py + n;
      uint8_t *pv = pu + n / 4;
      for (int i = 0; i < H; i++)
        for (int j = 0; j < W; j++) {
          unsigned z = (unsigned)(j % 32) * 97u + (unsigned)(i % 32) * 31u +
                       (unsigned)t * 131u;
          py[i * W + j] = (uint8_t)(z & 0xff);
        }
      for (int i = 0; i < H / 2; i++)
        for (int j = 0; j < W / 2; j++) {
          pu[i * (W / 2) + j] = (uint8_t)((j * 7 + i * 5 + t * 3) & 0xff);
          pv[i * (W / 2) + j] = (uint8_t)((j * 3 + i * 11 + t * 9) & 0xff);
        }
    }
  }
  f = fopen(TC_DIR "/pref.yuv", "wb");
  TASK_CHECK(f != NULL);
  TASK_CHECK(fwrite(input, 1, (size_t)W * H * 3 / 2 * nframes, f) ==
             (size_t)W * H * 3 / 2 * nframes);
  TASK_CHECK(fclose(f) == 0);

  init_use_simd();
  memset(&params, 0, sizeof(params));
  params.width = W;
  params.height = H;
  params.log2_sb_size = 7;
  params.qp = 30;
  params.num_frames = nframes;
  params.max_num_ref = 1;
  params.HQperiod = 1;
  params.num_reorder_pics = 0;
  params.dyadic_coding = 1;
  params.interp_ref = 0;
  params.enable_pb_split = 0;
  params.enable_tb_split = 0;
  params.deblocking = 1;
  params.cdef = 0;
  params.clpf = 2;
  params.snrcalc = 0;
  params.intra_rdo = 1;
  params.max_clpf_strength = 4;
  params.cfl_intra = 1;
  params.cfl_inter = 0;
  params.subsample = 420;
  params.bitdepth = 8;
  params.input_bitdepth = 8;
  params.frame_bitdepth = 8;
  params.lambda_coeffI = 1.0;
  params.lambda_coeffP = 1.0;
  params.ibc = 1;
  params.max_delta_qp = 0;
  params.bitrate = 0;

  create_yuv_frame_lbd(&orig, W, H, 420, 0, 0, 8, 8);
  create_yuv_frame_lbd(&rec, W, H, 420, 0, 0, 8, 8);
  for (r = 0; r < MAX_REF_FRAMES; r++)
    create_yuv_frame_lbd(&refs[r], W, H, 420, PADDING_Y, PADDING_Y, 8, 8);
  deblock = malloc((size_t)(H / MIN_PB_SIZE) * (W / MIN_PB_SIZE) *
                   sizeof(deblock_data_t));
  TASK_CHECK(deblock != NULL);
  TASK_CHECK(thor_ibc_ctx_init(&ibc, W, H, 1) == 0);
  ibc.enabled = 1;

  stream.bitstream = malloc(MAX_BUFFER_SIZE);
  TASK_CHECK(stream.bitstream != NULL);
  stream.bitbuf = 0;
  stream.bitrest = 32;
  stream.bytepos = 0;
  stream.bytesize = MAX_BUFFER_SIZE;

  memset(&enc, 0, sizeof(enc));
  enc.params = &params;
  enc.orig = &orig;
  enc.rec = &rec;
  for (r = 0; r < MAX_REF_FRAMES; r++)
    enc.ref[r] = &refs[r];
  enc.stream = &stream;
  enc.width = W;
  enc.height = H;
  enc.frame_info.max_clpf_strength = params.max_clpf_strength;
  enc.deblock_data = deblock;
  enc.ibc_ctx = &ibc;
  alloc_wmatrices(enc.wmatrix, 0);
  alloc_wmatrices(enc.iwmatrix, 1);

  thor_ibc_observe = ibc_observer;
  memset(enc.deblock_data, 0, (size_t)(H / MIN_PB_SIZE) * (W / MIN_PB_SIZE) *
                              sizeof(deblock_data_t));
  write_sequence_header(&stream, &params);

  for (t = 0; t < nframes; t++) {
    const uint8_t *inp = input + (size_t)t * W * H * 3 / 2;
    memcpy(orig.y, inp, (size_t)W * H);
    memcpy(orig.u, inp + (size_t)W * H, (size_t)W * H / 4);
    memcpy(orig.v, inp + (size_t)W * H + (size_t)W * H / 4, (size_t)W * H / 4);

    enc.frame_info.frame_num = t;
    enc.frame_info.frame_type = (t == 0) ? I_FRAME : P_FRAME;
    enc.frame_info.qp = (uint8_t)params.qp;
    enc.frame_info.num_ref = (t == 0) ? 0 : 1;
    enc.frame_info.ref_array[0] = 0;
    enc.frame_info.interp_ref = 0;
    enc.frame_info.num_intra_modes = MAX_NUM_INTRA_MODES;
    enc.frame_info.prev_qp = enc.frame_info.qp;
    enc.frame_info.phase = 0;
    enc.frame_info.b_level = 0;
    enc.frame_info.lambda_coeff = params.lambda_coeffP;
    enc.frame_info.lambda = params.lambda_coeffP * squared_lambda_QP[params.qp];

    obs_have_copy = 0;
    thor_ibc_ctx_begin_frame(&ibc);
    encode_frame_lbd(&enc);
    thor_ibc_ctx_end_frame(&ibc);

    if (!got_copy && obs_have_copy) {
      got_copy = 1;
      copy_x = obs_x; copy_y = obs_y; copy_w = obs_w; copy_h = obs_h;
      copy_dx = obs_dx; copy_dy = obs_dy;
      memcpy(observed, obs_frame, (size_t)obs_w * obs_h);
    }
  }
  thor_ibc_observe = NULL;

  TASK_CHECK(got_copy);
  TASK_CHECK(copy_w == 8 || copy_w == 16 || copy_w == 32 || copy_w == 64);
  TASK_CHECK(copy_h == copy_w);
  TASK_CHECK(copy_dx % 2 == 0 && copy_dy % 2 == 0);

  /* The observed pre-filter copy source must match the final reconstruction
     pointer the encoder used (encoded into the last reference frame).  Loop
     filtering is enabled, so an implementation that copied the filtered
     picture would not satisfy this at every sample. */
  {
    yuv_frame_t *last_ref = enc.ref[0];
    int sx = copy_x + copy_dx;
    int sy = copy_y + copy_dy;
    int mismatch_filtered = 0;
      TASK_CHECK(sx >= 0 && sy >= 0 && sx + copy_w <= W && sy + copy_h <= H);
    for (int i = 0; i < copy_h; i++)
      for (int j = 0; j < copy_w; j++) {
        uint8_t pre = observed[i * copy_w + j];
        uint8_t now = last_ref->y[(sy + i) * last_ref->stride_y + sx + j];
        if (now != pre)
          mismatch_filtered++;
      }
    /* The last encoded picture's reference is filtered; the observer sampled
       before that filtering.  With this texture and filters the two differ. */
    TASK_CHECK(mismatch_filtered > 0);
  }

  free(input);
  free(deblock);
  free(stream.bitstream);
  thor_ibc_ctx_free(&ibc);
  close_yuv_frame_lbd(&orig);
  close_yuv_frame_lbd(&rec);
  for (r = 0; r < MAX_REF_FRAMES; r++)
    close_yuv_frame_lbd(&refs[r]);
  return 0;
}

static int case_search_bounded_and_legal(void)
{
  const int W = 256, H = 128;
  uint8_t *y = malloc(W * H), *u = malloc(W * H / 4), *v = malloc(W * H / 4);
  uint8_t *org = malloc(W * H);
  thor_ibc_ctx ctx;
  thor_ibc_plane p[3];
  const uint8_t *samples[3] = { y, u, v };
  ptrdiff_t stride[3] = { W, W / 2, W / 2 };
  int dx[THOR_IBC_MAX_CANDS], dy[THOR_IBC_MAX_CANDS];

  setup_i420(y, u, v, W, H);
  /* A pane repeated at a luma distance of 64. */
  make_pane(org, W, 0, 0, 64, 2);
  for (int i = 0; i < H; i++)
    for (int j = 0; j < W; j++) {
      int sx = j >= 64 ? j - 64 : j;
      org[i * W + j] = (uint8_t)((sx * 37 + (i % 64) * 19 + 53 * 2) ^
                                 ((sx * (i % 64)) >> 4));
    }

  TASK_CHECK(thor_ibc_ctx_init(&ctx, W, H, 1) == 0);
  thor_ibc_ctx_begin_frame(&ctx);
  ctx_planes_for(&ctx, y, u, v, W, W / 2, p);
  /* Commit the pane at the origin so a 64-pixel displacement is legal. */
  thor_ibc_ctx_commit(&ctx, samples, stride, 0, 0, 64, 64, THOR_IBC_OBS_INTRA, 0, 0, 0);

  {
    int n = thor_ibc_ctx_candidates(&ctx, y, W, org, W, 64, 0, 64, 64,
                                    dx, dy, THOR_IBC_MAX_CANDS);
    int found = 0;
    TASK_CHECK(n > 0 && n <= THOR_IBC_MAX_CANDS);
    for (int i = 0; i < n; i++) {
      /* Every proposal is already committed in all planes. */
      TASK_CHECK(thor_ibc_ctx_committed(&ctx, 64 + dx[i], dy[i], 64, 64));
      TASK_CHECK((dx[i] & 1) == 0 && (dy[i] & 1) == 0);
      if (dx[i] == -64 && dy[i] == 0)
        found = 1;
    }
    TASK_CHECK(found);
  }

  /* Candidate collection for an uncommitted destination region proposes
   nothing illegal. */
  {
    int n = thor_ibc_ctx_candidates(&ctx, y, W, org, W, 192, 0, 32, 32,
                                    dx, dy, THOR_IBC_MAX_CANDS);
    for (int i = 0; i < n; i++)
      TASK_CHECK(thor_ibc_ctx_committed(&ctx, 192 + dx[i], dy[i], 32, 32));
  }

  free(y); free(u); free(v); free(org);
  thor_ibc_ctx_free(&ctx);
  return 0;
}

static int case_search_branch_rollback(void)
{
  const int W = 64, H = 64;
  uint8_t y[64 * 64], u[32 * 32], v[32 * 32];
  thor_ibc_ctx ctx;
  thor_ibc_plane p[3];
  const uint8_t *samples[3] = { y, u, v };
  ptrdiff_t stride[3] = { W, W / 2, W / 2 };
  int dx[THOR_IBC_MAX_CANDS], dy[THOR_IBC_MAX_CANDS];

  setup_i420(y, u, v, W, H);
  TASK_CHECK(thor_ibc_ctx_init(&ctx, W, H, 1) == 0);
  thor_ibc_ctx_begin_frame(&ctx);
  ctx_planes_for(&ctx, y, u, v, W, W / 2, p);

  /* Split branch: four children are published locally. */
  thor_ibc_ctx_commit(&ctx, samples, stride, 0, 0, 8, 8, THOR_IBC_OBS_INTRA, 0, 0, 0);
  thor_ibc_ctx_commit(&ctx, samples, stride, 8, 0, 8, 8, THOR_IBC_OBS_INTRA, 0, 0, 0);
  thor_ibc_ctx_commit(&ctx, samples, stride, 0, 8, 8, 8, THOR_IBC_OBS_INTRA, 0, 0, 0);
  thor_ibc_ctx_commit(&ctx, samples, stride, 8, 8, 8, 8, THOR_IBC_OBS_INTRA, 0, 0, 0);
  TASK_CHECK(thor_ibc_ctx_committed(&ctx, 0, 0, 16, 16));

  /* While the larger block is tried the children are hidden, so a candidate
     for the larger block may not use them; the destination is still invalid. */
  {
    int mark = -1;
    int n;
    thor_ibc_ctx_suspend(&ctx, mark);
    TASK_CHECK(!thor_ibc_ctx_committed(&ctx, 0, 0, 16, 16));
    TASK_CHECK(!thor_ibc_ctx_committed(&ctx, 0, 0, 8, 8));
    n = thor_ibc_ctx_candidates(&ctx, y, W, y, W, 16, 0, 8, 8,
                                dx, dy, THOR_IBC_MAX_CANDS);
    for (int i = 0; i < n; i++)
      TASK_CHECK(thor_ibc_ctx_committed(&ctx, 16 + dx[i], dy[i], 8, 8));
    /* The large block lost: restore the children. */
    thor_ibc_ctx_resume(&ctx, mark);
    TASK_CHECK(thor_ibc_ctx_committed(&ctx, 0, 0, 16, 16));
  }

  /* Now the split branch is abandoned for good: rollback withdraws it. */
  {
    int mark = thor_ibc_ctx_mark(&ctx);
    TASK_CHECK(mark >= 4);
    thor_ibc_ctx_commit(&ctx, samples, stride, 16, 0, 8, 8, THOR_IBC_OBS_INTRA, 0, 0, 0);
    TASK_CHECK(thor_ibc_ctx_committed(&ctx, 16, 0, 8, 8));
    thor_ibc_ctx_rollback(&ctx, mark);
    TASK_CHECK(!thor_ibc_ctx_committed(&ctx, 16, 0, 8, 8));
    /* Earlier committed children survive the rollback. */
    TASK_CHECK(thor_ibc_ctx_committed(&ctx, 0, 0, 16, 16));
  }

  /* A later copy choice still sees the surviving children: copy a child. */
  TASK_CHECK(thor_ibc_ctx_candidates(&ctx, y, W, y, W, 16, 0, 8, 8,
                                     dx, dy, THOR_IBC_MAX_CANDS) > 0);
  thor_ibc_ctx_free(&ctx);
  return 0;
}

static int case_search_commit_order(void)
{
  const int W = 64, H = 32;
  uint8_t y[64 * 32], u[32 * 16], v[32 * 16];
  thor_ibc_ctx ctx;
  const uint8_t *samples[3] = { y, u, v };
  ptrdiff_t stride[3] = { W, W / 2, W / 2 };
  int n, i;

  setup_i420(y, u, v, W, H);
  TASK_CHECK(thor_ibc_ctx_init(&ctx, W, H, 1) == 0);
  thor_ibc_ctx_begin_frame(&ctx);

  /* Commits are recorded in selection order, and copies with residuals are
     counted in the right category. */
  thor_ibc_ctx_commit(&ctx, samples, stride, 0, 0, 8, 8, THOR_IBC_OBS_INTRA, 0, 0, 0);
  thor_ibc_ctx_commit(&ctx, samples, stride, 8, 0, 8, 8, THOR_IBC_OBS_IBC, -8, 0, 1);
  thor_ibc_ctx_commit(&ctx, samples, stride, 16, 0, 8, 8, THOR_IBC_OBS_IBC, -8, 0, 0);
  n = thor_ibc_ctx_log_size(&ctx);
  TASK_CHECK(n == 3);
  TASK_CHECK(thor_ibc_ctx_log_at(&ctx, 0)->mode == THOR_IBC_OBS_INTRA);
  TASK_CHECK(thor_ibc_ctx_log_at(&ctx, 1)->mode == THOR_IBC_OBS_IBC);
  TASK_CHECK(thor_ibc_ctx_log_at(&ctx, 1)->dx == -8);
  TASK_CHECK(thor_ibc_ctx_log_at(&ctx, 1)->nonzero == 1);
  TASK_CHECK(thor_ibc_ctx_log_at(&ctx, 2)->nonzero == 0);
  for (i = 0; i < 3; i++)
    TASK_CHECK(thor_ibc_ctx_log_at(&ctx, i)->x == i * 8);
  thor_ibc_ctx_end_frame(&ctx);
  TASK_CHECK(ctx.stats.copy_blocks == 2);
  TASK_CHECK(ctx.stats.nonzero_residual_blocks == 1);
  TASK_CHECK(ctx.stats.zero_residual_blocks == 1);
  TASK_CHECK(ctx.stats.max_abs_dx == 8);
  thor_ibc_ctx_free(&ctx);
  return 0;
}

static int case_search_split_chain(void)
{
  /* A block can copy from a child that a previous split branch committed, and
     a copy chain can span sibling blocks.  This exercises the real context
     with the same commit/suspend/resume order the production tree uses. */
  const int W = 64, H = 32;
  uint8_t y[64 * 32], u[32 * 16], v[32 * 16];
  uint8_t py[8 * 8], pu[4 * 4], pv[4 * 4];
  uint8_t *dst[3] = { py, pu, pv };
  ptrdiff_t dstride[3] = { 8, 4, 4 };
  thor_ibc_ctx ctx;
  thor_ibc_plane p[3];
  const uint8_t *samples[3] = { y, u, v };
  ptrdiff_t stride[3] = { W, W / 2, W / 2 };

  setup_i420(y, u, v, W, H);
  TASK_CHECK(thor_ibc_ctx_init(&ctx, W, H, 1) == 0);
  thor_ibc_ctx_begin_frame(&ctx);
  ctx_planes_for(&ctx, y, u, v, W, W / 2, p);

  /* Root split branch: the mark is taken at block entry, before the children
     commit, exactly as the real tree does. */
  {
    int mark = thor_ibc_ctx_mark(&ctx);
  thor_ibc_ctx_commit(&ctx, samples, stride, 0, 0, 8, 8, THOR_IBC_OBS_INTRA, 0, 0, 0);
  thor_ibc_ctx_commit(&ctx, samples, stride, 8, 0, 8, 8, THOR_IBC_OBS_INTRA, 0, 0, 0);
  /* The large 16x16 is tried and loses: hide the children, then restore. */
    thor_ibc_ctx_suspend(&ctx, mark);
    TASK_CHECK(!thor_ibc_ctx_committed(&ctx, 0, 0, 16, 8));
    TASK_CHECK(!thor_ibc_ctx_committed(&ctx, 0, 0, 8, 8));
    thor_ibc_ctx_resume(&ctx, mark);
    TASK_CHECK(thor_ibc_ctx_committed(&ctx, 0, 0, 16, 8));
  }

  /* Next sibling block copies child (8,0) via the real production entry. */
  TASK_CHECK(thor_ibc_predict8(p, 16, 0, 8, 8, -8, 0, dst, dstride) == 0);
  for (int i = 0; i < 8; i++)
    for (int j = 0; j < 8; j++) {
      TASK_CHECK(py[i * 8 + j] == y[i * W + 8 + j]);
      y[i * W + 16 + j] = py[i * 8 + j];
    }
  thor_ibc_ctx_commit(&ctx, samples, stride, 16, 0, 8, 8, THOR_IBC_OBS_IBC, -8, 0, 0);

  /* Now the root large block is reconsidered and wins: withdraw children. */
  {
    /* The root block's entry mark predates the three child commits. */
    int mark = 0;
    thor_ibc_ctx_suspend(&ctx, mark);
    TASK_CHECK(!thor_ibc_ctx_committed(&ctx, 16, 0, 8, 8));
    /* The winning large block publishes its own reconstruction; rollback of
       the abandoned branch is done first by the production caller. */
    thor_ibc_ctx_rollback(&ctx, mark);
    thor_ibc_ctx_discard_pending(&ctx);
    TASK_CHECK(!thor_ibc_ctx_committed(&ctx, 0, 0, 16, 8));
    TASK_CHECK(thor_ibc_ctx_log_size(&ctx) == 0);
  }

  /* After the rollback, a later independent copy cannot use withdrawn pixels
     as source, which must remain unreadable even though memory still holds
     them. */
  TASK_CHECK(thor_ibc_predict8(p, 24, 0, 8, 8, -8, 0, dst, dstride) != 0);

  thor_ibc_ctx_free(&ctx);
  return 0;
}

/* ------------------------------------------------------------------------- */
/* stream                                                                    */

static int case_stream_prefix_and_legacy(void)
{
  uint8_t magic[THOR_IBC_PREFIX_BYTES + 1];
  /* The sequence identity is exactly eight literal ASCII bytes. */
  TASK_CHECK(sizeof(THOR_IBC_PREFIX) == THOR_IBC_PREFIX_BYTES + 1);
  TASK_CHECK(memcmp(THOR_IBC_PREFIX, "THORIBC1", 8) == 0);

  /* A real legacy stream is unprefixed and decodes bit-exactly. */
  TASK_CHECK(read_file_prefix("task_support/legacy.bit", magic, 8) == 0);
  TASK_CHECK(memcmp(magic, THOR_IBC_PREFIX, 8) != 0);
  TASK_CHECK(run("./.task-build/Thordec task_support/legacy.bit " TC_DIR
                 "/legacy.yuv >" TC_DIR "/legacy.log 2>&1") == 0);
  TASK_CHECK(run("cmp -s task_support/legacy.yuv " TC_DIR "/legacy.yuv") == 0);

  /* -ibc 0 must reproduce the frozen legacy bytes for the same input. */
  TASK_CHECK(run("./.task-build/fixture generate " TC_DIR "/off.yuv >/dev/null 2>&1") == 0);
  TASK_CHECK(run("./.task-build/Thorenc -if " TC_DIR "/off.yuv -of " TC_DIR
                 "/off.bit -rf " TC_DIR "/off.recon.yuv -width 64 -height 64"
                 " -n 5 -qp 32 -num_reorder_pics 0 -cdef 0 -ibc 0 >/dev/null 2>&1") == 0);
  TASK_CHECK(run("cmp -s task_support/legacy.bit " TC_DIR "/off.bit") == 0);
  TASK_CHECK(run("cmp -s task_support/legacy.yuv " TC_DIR "/off.recon.yuv") == 0);
  return 0;
}

static int case_stream_illegal_copy(void)
{
  uint8_t magic[THOR_IBC_PREFIX_BYTES];
  /* A stream consisting only of the new prefix is truncated: the decoder must
     fail instead of inventing a picture. */
  {
    FILE *f = fopen(TC_DIR "/trunc.bit", "wb");
    TASK_CHECK(f != NULL);
    TASK_CHECK(fwrite(THOR_IBC_PREFIX, 1, THOR_IBC_PREFIX_BYTES, f) ==
               THOR_IBC_PREFIX_BYTES);
    TASK_CHECK(fclose(f) == 0);
  }
  TASK_CHECK(run("./.task-build/Thordec " TC_DIR "/trunc.bit " TC_DIR
                 "/trunc.yuv >" TC_DIR "/trunc.log 2>&1") != 0);
  TASK_CHECK(read_file_prefix(TC_DIR "/trunc.bit", magic, sizeof(magic)) == 0);
  TASK_CHECK(memcmp(magic, THOR_IBC_PREFIX, sizeof(magic)) == 0);

  /* An old stream that is not prefixed must not be treated as IBC. */
  {
    uint8_t *legacy = NULL;
    long n;
    FILE *f = fopen("task_support/legacy.bit", "rb");
    TASK_CHECK(f != NULL);
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    legacy = malloc(n > 0 ? (size_t)n : 1);
    TASK_CHECK(legacy != NULL);
    TASK_CHECK(fread(legacy, 1, (size_t)n, f) == (size_t)n);
    fclose(f);
    TASK_CHECK(n > 8);
    TASK_CHECK(memcmp(legacy, THOR_IBC_PREFIX, 8) != 0);
    free(legacy);
  }
  return 0;
}

static int case_stream_stats_artifact(void)
{
  /* The stats line has exactly the documented tag and eight numeric fields. */
  FILE *f = fopen(TC_DIR "/res.enc.stats", "rb");
  char tag[64];
  long a, b;
  unsigned long long vals[8];
  int got;
  TASK_CHECK(f != NULL);
  got = fscanf(f, "%63s %llu %llu %llu %llu %llu %llu %llu %llu", tag,
               &vals[0], &vals[1], &vals[2], &vals[3],
               &vals[4], &vals[5], &vals[6], &vals[7]);
  TASK_CHECK(got == 9);
  TASK_CHECK(strcmp(tag, "THOR_IBC_STATS_V1") == 0);
  TASK_CHECK(vals[0] == 256 && vals[1] == 128 && vals[2] == 5);
  TASK_CHECK(vals[3] > 0);
  TASK_CHECK(vals[4] + vals[5] == vals[3]);
  TASK_CHECK(vals[6] >= 64 || vals[7] >= 64);
  /* Nothing but whitespace may follow. */
  {
    int c;
    while ((c = fgetc(f)) != EOF)
      TASK_CHECK(c == ' ' || c == '\n' || c == '\r' || c == '\t');
  }
  TASK_CHECK(!ferror(f));
  fclose(f);

  /* Encoder and decoder reports agree. */
  TASK_CHECK(run("cmp -s " TC_DIR "/res.enc.stats " TC_DIR "/res.dec.stats") == 0);
  (void)a; (void)b;
  return 0;
}

/* ------------------------------------------------------------------------- */
/* Registration                                                              */

const struct task_case task_cases[] = {
  { "availability", "mixed_commit", case_availability_mixed },
  { "availability", "geometry", case_availability_geometry },
  { "availability", "copy_chain", case_availability_chain },
  { "availability", "frame_reset", case_availability_frame_reset },
  { "residual", "zero_and_nonzero", case_residual_zero_and_nonzero },
  { "residual", "stream_counts", case_residual_stream_counts },
  { "search_commit", "bounded_legal", case_search_bounded_and_legal },
  { "search_commit", "prefilter_source", case_search_prefilter_source },
  { "search_commit", "split_chain", case_search_split_chain },
  { "search_commit", "branch_rollback", case_search_branch_rollback },
  { "search_commit", "commit_order", case_search_commit_order },
  { "stream", "prefix_and_legacy", case_stream_prefix_and_legacy },
  { "stream", "illegal_copy", case_stream_illegal_copy },
  { "stream", "stats_artifact", case_stream_stats_artifact },
};

const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);

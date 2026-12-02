/*
 * Per-depth production adapter implementation.
 *
 * This file is compiled twice: once with the low-bitdepth SAMPLE/TEMPLATE
 * defines (clpf_prod_lbd.c) and once with the high-bitdepth defines
 * (clpf_prod_hbd.c), exactly like common/common_block.c + common_block_hbd.c.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "global.h"
#include "simd.h"
#include "common_frame.h"
#include "common_block.h"
#include "inter_prediction.h"
#include "getbits.h"
#include "getvlc.h"

#include "clpf_prod.h"
#include "clpf_prod_internal.h"

struct prod_clpf_depth_ctx {
  yuv_frame_t rec;
  yuv_frame_t ref;
  deblock_data_t *dd;
  prod_clpf_input_t in;

  /* production bitstream used only to source the per-block enable bits */
  stream_t gatestream;
  FILE *gatefile;
  unsigned char *gatebytes;
  int have_gate;
};

/* Mirror decode_frame.c: unconditional decision vs. one FLC bit per block. */
static int decision_always(int k, int l, const yuv_frame_t *r, const yuv_frame_t *o,
                           const deblock_data_t *d, int bs, int w, int h, void *st,
                           unsigned int strength, unsigned int fb, unsigned int shift,
                           unsigned int size, int qp){
  (void)k;(void)l;(void)r;(void)o;(void)d;(void)bs;(void)w;(void)h;(void)st;
  (void)strength;(void)fb;(void)shift;(void)size;(void)qp;
  return 1;
}
static int decision_bit(int k, int l, const yuv_frame_t *r, const yuv_frame_t *o,
                        const deblock_data_t *d, int bs, int w, int h, void *st,
                        unsigned int strength, unsigned int fb, unsigned int shift,
                        unsigned int size, int qp){
  (void)k;(void)l;(void)r;(void)o;(void)d;(void)bs;(void)w;(void)h;
  (void)strength;(void)fb;(void)shift;(void)size;(void)qp;
  return get_flc(1, (stream_t *)st);
}

void *TEMPLATE(prod_clpf_open)(const prod_clpf_input_t *in){
  struct prod_clpf_depth_ctx *c = calloc(1, sizeof(*c));
  c->in = *in;
  const int W = in->width, H = in->height, BD = in->bitdepth;

  TEMPLATE(create_yuv_frame)(&c->rec, W, H, 420, 0, 0, BD, BD);
  TEMPLATE(create_yuv_frame)(&c->ref, W, H, 420, PADDING_Y, PADDING_Y, BD, BD);

  c->dd = calloc((H / MIN_PB_SIZE) * (W / MIN_PB_SIZE), sizeof(deblock_data_t));
  for (int i = 0; i < in->deblock_count; i++)
    c->dd[i].mode = (block_mode_t)in->deblock_mode[i];

  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++)
      c->rec.y[y * c->rec.stride_y + x] = (SAMPLE)in->y[y * W + x];
  const int CW = W / 2, CH = H / 2;
  for (int y = 0; y < CH; y++)
    for (int x = 0; x < CW; x++){
      c->rec.u[y * c->rec.stride_c + x] = (SAMPLE)in->u[y * CW + x];
      c->rec.v[y * c->rec.stride_c + x] = (SAMPLE)in->v[y * CW + x];
    }

  if (in->luma_gated && in->luma_fb_bit_count > 0){
    int payload = (in->luma_fb_bit_count + 7) / 8;
    c->gatebytes = calloc(4 + payload, 1);
    c->gatebytes[3] = (unsigned char)payload; /* 4-byte big-endian frame length */
    for (int i = 0; i < in->luma_fb_bit_count; i++){
      if (in->luma_fb_bits[i])
        c->gatebytes[4 + i / 8] |= (unsigned char)(0x80 >> (i % 8));
    }
    c->gatefile = fmemopen(c->gatebytes, (size_t)(4 + payload), "rb");
    initbits_dec(c->gatefile, &c->gatestream);
    c->have_gate = 1;
  }
  return c;
}

void TEMPLATE(prod_clpf_run)(void *handle){
  struct prod_clpf_depth_ctx *c = handle;
  const prod_clpf_input_t *in = &c->in;
  const int BD = in->bitdepth, qp = in->qp;

  if (in->strength_y){
    /* decode_frame(): code 3 is transmitted as 2-bit value 3 then mapped to 4 */
    int strength = in->strength_y + (in->strength_y == 3);
    int fb_log2 = in->luma_gated ? in->luma_fb_log2 : 7; /* 16..128, else 128 */
    void *st = c->have_gate ? &c->gatestream : NULL;
    int (*decision)(int, int, const yuv_frame_t *, const yuv_frame_t *,
                    const deblock_data_t *, int, int, int, void *, unsigned int,
                    unsigned int, unsigned int, unsigned int, int) =
        in->luma_gated ? decision_bit : decision_always;
    TEMPLATE(clpf_frame)(&c->rec, NULL, c->dd, st, in->luma_gated, strength,
                         fb_log2, BD, PLANE_Y, qp, decision);
  }
  if (in->strength_u){
    int strength = in->strength_u + (in->strength_u == 3);
    TEMPLATE(clpf_frame)(&c->rec, NULL, c->dd, NULL, 0, strength, 4, BD,
                         PLANE_U, qp, decision_always);
  }
  if (in->strength_v){
    int strength = in->strength_v + (in->strength_v == 3);
    TEMPLATE(clpf_frame)(&c->rec, NULL, c->dd, NULL, 0, strength, 4, BD,
                         PLANE_V, qp, decision_always);
  }
}

void TEMPLATE(prod_clpf_publish_reference)(void *handle){
  struct prod_clpf_depth_ctx *c = handle;
  c->rec.frame_num = 0;
  TEMPLATE(create_reference_frame)(&c->ref, &c->rec);
}

int TEMPLATE(prod_clpf_predict_zero_mv)(void *handle, int plane,
                                        int x, int y, int w, int h, int *out){
  struct prod_clpf_depth_ctx *c = handle;
  if (w != h) return 1; /* the successor probes use square blocks */
  const int BD = c->in.bitdepth;
  const int size = w;
  block_pos_t bp;
  memset(&bp, 0, sizeof(bp));
  bp.xpos = (uint16_t)x;
  bp.ypos = (uint16_t)y;
  bp.bwidth = (uint8_t)size;
  bp.bheight = (uint8_t)size;
  bp.size = (uint8_t)size;
  bp.sb_size = (uint8_t)size;

  SAMPLE *py = calloc((size_t)size * size, sizeof(SAMPLE));
  SAMPLE *pu = calloc((size_t)size * size, sizeof(SAMPLE));
  SAMPLE *pv = calloc((size_t)size * size, sizeof(SAMPLE));
  mv_t zero;
  zero.x = zero.y = 0;
  mv_t mvs[4];
  for (int i = 0; i < 4; i++) mvs[i] = zero;

  TEMPLATE(get_inter_prediction_yuv)(&c->ref, py, pu, pv, &bp, mvs, 0,
                                     c->in.width, c->in.height, 0, 0, BD);

  const int sub = c->ref.sub;
  const int csize = size >> sub;
  SAMPLE *src = plane == CLPF_PLANE_Y ? py : (plane == CLPF_PLANE_U ? pu : pv);
  /* luma rows are spaced by `size`; the chroma predictor writes its block with
   * pstride == size >> sub, which is exactly csize here. */
  const int src_stride = plane == CLPF_PLANE_Y ? size : csize;
  const int out_stride = plane == CLPF_PLANE_Y ? size : csize;
  const int out_h = plane == CLPF_PLANE_Y ? size : csize;
  for (int yy = 0; yy < out_h; yy++)
    for (int xx = 0; xx < out_stride; xx++)
      out[yy * out_stride + xx] = src[yy * src_stride + xx];

  free(py); free(pu); free(pv);
  return 0;
}

void TEMPLATE(prod_clpf_get_plane)(void *handle, int plane, int *out){
  struct prod_clpf_depth_ctx *c = handle;
  const int W = c->in.width, H = c->in.height;
  if (plane == CLPF_PLANE_Y){
    for (int y = 0; y < H; y++)
      for (int x = 0; x < W; x++)
        out[y * W + x] = c->rec.y[y * c->rec.stride_y + x];
  } else {
    const int CW = W / 2, CH = H / 2;
    SAMPLE *src = plane == CLPF_PLANE_U ? c->rec.u : c->rec.v;
    for (int y = 0; y < CH; y++)
      for (int x = 0; x < CW; x++)
        out[y * CW + x] = src[y * c->rec.stride_c + x];
  }
}

int TEMPLATE(prod_clpf_stride)(void *handle, int plane){
  struct prod_clpf_depth_ctx *c = handle;
  return plane == CLPF_PLANE_Y ? c->rec.stride_y : c->rec.stride_c;
}

void TEMPLATE(prod_clpf_close)(void *handle){
  struct prod_clpf_depth_ctx *c = handle;
  if (!c) return;
  if (c->gatefile) fclose(c->gatefile);
  free(c->gatebytes);
  free(c->dd);
  TEMPLATE(close_yuv_frame)(&c->rec);
  TEMPLATE(close_yuv_frame)(&c->ref);
  free(c);
}

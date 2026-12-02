/*
 * Production CLPF adapter.
 *
 * Unlike the oracle, this code is a thin driver over the exact production
 * functions the decoder uses:
 *   - clpf_frame_lbd() / clpf_frame_hbd()  (common/common_frame.c)
 *   - create_reference_frame_*()
 *   - get_inter_prediction_luma_*() / get_inter_prediction_chroma()
 *
 * The hand-written input planes, deblock modes and per-block enable bits are
 * supplied by the test; nothing about the expected output is hard coded here.
 */
#ifndef CLPF_PROD_H
#define CLPF_PROD_H

#include <stdint.h>

#define CLPF_PLANE_Y 0
#define CLPF_PLANE_U 1
#define CLPF_PLANE_V 2

typedef struct prod_clpf_ctx prod_clpf_ctx_t;

typedef struct {
  int width;          /* luma visible width  (multiple of 8)            */
  int height;         /* luma visible height (multiple of 8)            */
  int bitdepth;       /* 8 or 10                                         */
  int qp;             /* frame qp (drives damping)                       */
  const int *y;       /* width*height luma source values                 */
  const int *u;       /* (w/2)*(h/2) chroma source values (4:2:0)        */
  const int *v;
  /* deblock_data mode per MIN_PB_SIZE (4) luma-grid entry, 0..width/4-1 */
  const unsigned char *deblock_mode;
  int deblock_count;

  /* CLPF control as it appears on the wire (base strengths, pre depth shift) */
  int strength_y, strength_u, strength_v;   /* 0..3, 0 disables a plane  */
  int luma_fb_log2;                         /* luma filter-block log2    */
  int luma_gated;                           /* read per-block enable bits */
  const unsigned char *luma_fb_bits;        /* gating bits, MSB-first     */
  int luma_fb_bit_count;
} prod_clpf_input_t;

/* Build frames/deblock storage and load the hand-written source. */
prod_clpf_ctx_t *prod_clpf_open(const prod_clpf_input_t *in);

/* Run the three-plane production CLPF exactly as decode_frame() does. */
void prod_clpf_run(prod_clpf_ctx_t *ctx);

/* Publish the filtered frame as a padded reference (production routine). */
void prod_clpf_publish_reference(prod_clpf_ctx_t *ctx);

/*
 * Integer, zero-MV prediction from the published reference over a rectangle,
 * using the production inter predictor. Used to prove a successor frame sees
 * the filtered samples. Returns 0 on success.
 */
int prod_clpf_predict_zero_mv(prod_clpf_ctx_t *ctx, int plane,
                              int x, int y, int w, int h, int *out);

/* Copy the visible (filtered) plane out, row-major, into caller storage. */
void prod_clpf_get_plane(prod_clpf_ctx_t *ctx, int plane, int *out);
/* Report the production frame stride (samples) for a plane. */
int prod_clpf_stride(prod_clpf_ctx_t *ctx, int plane);

void prod_clpf_close(prod_clpf_ctx_t *ctx);

#endif

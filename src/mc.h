/*Daala video codec
Copyright (c) 2006-2013 Daala project contributors.  All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

- Redistributions of source code must retain the above copyright notice, this
  list of conditions and the following disclaimer.

- Redistributions in binary form must reproduce the above copyright notice,
  this list of conditions and the following disclaimer in the documentation
  and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.*/

#if !defined(_mc_H)
# define _mc_H (1)

typedef struct od_mv_grid_pt od_mv_grid_pt;

/*Geometry of a motion-compensation source plane that is not necessarily
  embedded in the codec's edge-replicated reference layout.

  `data` points at pixel (0,0) of the visible readable rectangle.
  `xstride`/`ystride` are distances in bytes between horizontally and
  vertically adjacent pixels (1 and 2 for 8-bit and two-byte planes
  respectively; `ystride` may include arbitrary inter-row padding).
  `width`/`height` are the visible rectangle dimensions in pixels.
  `high_depth` selects the two-bytes-per-pixel (FPR) filter arithmetic.
  `edge_padded` is non-zero when the plane already carries at least
  OD_RESAMPLE_PADDING pixels of replicated border around `data` (the layout
  used by the internal reference buffers). Such planes always take the
  original kernel path; a bare plane is checked once per prediction and
  only falls back to the bounded edge-clamping kernel when a tap leaves
  the readable rectangle.*/
typedef struct od_mc_plane {
  const unsigned char *data;
  int xstride;
  int ystride;
  int width;
  int height;
  int high_depth;
  int edge_padded;
} od_mc_plane;

# include "state.h"

/*Indexing of vetices and edges:
  0--0--1
  |     |
  3     1
  |     |
  3--2--2

  Interpolation formulas:
  i = horizontal position in the destination block, 0...blk_sz - 1
  j = vertical position  in the destination block, 0...blk_sz - 1
  blk_sz = length of an edge in the destination block in pixels
  blk_sz2 = blk_sz*blk_sz
  w[k] = bilinear weight of vertex k:
  w[0] = (blk_sz - i)*(blk_sz - j)/blk_sz2
  w[1] = i*(blk_sz - j)/blk_sz2
  w[2] = i*j/blk_sz2
  w[3] = (blk_sz - i)*j/blk_sz2
  sw[k, oc] = BLEND weight of vertex k in a block with two unsplit edges and
   outside corner oc:
  sw[oc + 0, oc] = w[oc] + w[oc + 1]/2 + w[oc + 3]/2
  sw[oc + 1, oc] = w[oc + 1]/2
  sw[oc + 2, oc] = w[oc + 2]
  sw[oc + 3, oc] = w[oc + 3]/2
  m[k] = motion vector k
  src[m] = source image value of pixel (i, j) offset by the given motion
   vector, bilinearly interpolated from the values at half-pel locations.
  Basic OBMC blending is then just
    src[m[0]]*w[0] + src[m[1]]*w[1] + src[m[2]]*w[2] + src[m[3]]*w[3]

  Subpel at resolutions finer than halfpel is done with bilinear interpolation.
  First, horizontal interpolation is done, and the result is truncated to
   an integer, followed by vertical interpolation and truncation to an
   integer.

  Lots of indexing and finite differences where tiny errors may be made here.
  This is also a good candidate for SIMD optimization.*/

/*We very intentionally do NOT use the quadtree data structure proposed by
   Balmelli, as it is encumbered by patents.
  Fortunately, our relatively limited levels of subdivision makes it mostly
   unnecessary.*/
struct od_mv_grid_pt {
  /*The x, y offsets of the motion vector in units of 1/8th pixels.*/
  int mv[2];
  /*The motion vector for backward prediction.*/
  int mv1[2];
  /*Whether or not this MV actually has a valid value.*/
  unsigned valid:1;
  /*The ref image that this MV points into.*/
  /*For P frame, 0:golden frame, 1:previous frame. */
  /*For B frame, 1:previous frame, 2:next frame, 3:both frames.*/
  unsigned ref:3;
};

extern const int16_t OD_SUBPEL_FILTER_SET[8][8];

#define OD_SUBPEL_FILTER_TAP_SIZE (6)
#define OD_SUBPEL_COEFF_SCALE (7)
#define OD_SUBPEL_COEFF_SCALE2 (OD_SUBPEL_COEFF_SCALE << 1)
#define OD_SUBPEL_RND_OFFSET2 (1 << (OD_SUBPEL_COEFF_SCALE2 - 1))
#define OD_SUBPEL_RND_OFFSET3 (OD_SUBPEL_RND_OFFSET2 \
 + (128 << OD_SUBPEL_COEFF_SCALE2))
#define OD_SUBPEL_RND_OFFSET4 ((1 << (OD_SUBPEL_COEFF_SCALE - 1)) \
 + (128 << OD_SUBPEL_COEFF_SCALE))
#define OD_SUBPEL_TOP_APRON_SZ (OD_SUBPEL_FILTER_TAP_SIZE/2 - 1)
#define OD_SUBPEL_BOTTOM_APRON_SZ (OD_SUBPEL_FILTER_TAP_SIZE/2)
#define OD_SUBPEL_BUFF_APRON_SZ (OD_SUBPEL_TOP_APRON_SZ \
 + OD_SUBPEL_BOTTOM_APRON_SZ)
#define OD_SUBPEL_COEFF_NORMALIZE (128 << OD_SUBPEL_COEFF_SCALE)

void od_mc_predict_singleref(od_state *state, unsigned char *dst, int dystride,
 const unsigned char *src, int systride, const int32_t mvx[4],
 const int32_t mvy[4], int oc, int s, int log_xblk_sz, int log_yblk_sz);
void od_mc_predict(od_state *state, unsigned char *dst, int dystride,
 const unsigned char *src[4], int systride, const int32_t mvx[4],
 const int32_t mvy[4], int oc, int s, int log_xblk_sz, int log_yblk_sz);

/*Returns non-zero if every source sample read by the 1/8-pel kernel for
  the block at (bx,by) with the given motion vector lies inside the
  visible rectangle described by pl. (bx,by) is the block origin in the
  plane's visible pixel grid. This is a whole-prediction check, so a
  fully in-plane block keeps the original kernel without per-pixel
  bounds tests.*/
int od_mc_plane_contains(const od_mc_plane *pl, int bx, int by,
 int32_t mvx, int32_t mvy, int log_xblk_sz, int log_yblk_sz);

/*Single fixed-MV prediction from a plane without a replicated edge ring.
  Samples outside the visible rectangle are resolved by clamping their
  coordinate to the nearest border pixel, reconstructing exactly the
  edge replication produced for the padded internal references. The
  filter order, scaling, rounding offsets and signed-shift semantics are
  identical to od_mc_predict1fmv8_c()/od_mc_predict1fmv16_c().*/
void od_mc_predict1fmv_plane8_c(unsigned char *dst,
 const od_mc_plane *pl, int bx, int by, int32_t mvx, int32_t mvy,
 int log_xblk_sz, int log_yblk_sz);
void od_mc_predict1fmv_plane16_c(unsigned char *dst,
 const od_mc_plane *pl, int bx, int by, int32_t mvx, int32_t mvy,
 int log_xblk_sz, int log_yblk_sz);

/*Geometry-aware equivalent of od_mc_predict(). planes[k] describes the
  reference surface used by OBMC vertex k (the four descriptors may
  select different references). (bx,by) is the common block origin in
  the visible-plane pixel grid. Reference selection, per-vertex
  prediction, multi-surface blending and the encoder/decoder shared
  results are unchanged from od_mc_predict().*/
void od_mc_predict_planes(od_state *state, unsigned char *dst, int dystride,
 const od_mc_plane *planes[4], int bx, int by,
 const int32_t mvx[4], const int32_t mvy[4], int oc, int s,
 int log_xblk_sz, int log_yblk_sz);

/*Fill a geometry descriptor from a daala_image plane. Set edge_padded
  non-zero for the codec's internal reference images, which carry the
  replicated OD_BUFFER_PADDING ring; pass zero for a caller-supplied
  visible plane with only its real rectangle and strides.*/
void od_mc_plane_init(od_mc_plane *pl, const daala_image *img, int pli,
 int edge_padded);

void od_state_mvs_clear(od_state *state);
int od_mc_get_ref_predictor(od_state *state, int vx, int vy, int level);
int od_state_get_predictor(od_state *state, int pred[2],
 int vx, int vy, int level, int mv_res, int ref);

int od_mv_split_flag_ctx(od_mv_grid_pt **grid, int vx, int vy,int level);
uint16_t *od_mv_split_flag_cdf(od_state *state, int vx, int vy, int level);

#endif

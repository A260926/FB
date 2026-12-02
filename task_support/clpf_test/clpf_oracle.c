/*
 * Independent CLPF reference oracle -- implementation.
 * See clpf_oracle.h for the contract and the math this re-derives.
 */
#include "clpf_oracle.h"

#include <stdlib.h>

#define ORACLE_MIN_PB_SIZE 4

static int o_min(int a, int b){ return a < b ? a : b; }
static int o_max(int a, int b){ return a > b ? a : b; }
static int o_isgn(int i){ return (i > 0) - (i < 0); }
static int o_ilog2(unsigned int x){ int n = 0; while (x >>= 1) n++; return n; }

/* Independent re-derivation of the production damping constraint. */
static int o_constrain(int diff, int strength, unsigned damping){
  if (strength == 0) return 0;
  int ax = abs(diff);
  int t = strength - (ax >> (damping - (unsigned)o_ilog2((unsigned int)strength)));
  if (t < 0) t = 0;
  if (t > ax) t = ax;
  return o_isgn(diff) * t;
}

/* Weighted 8-neighbour low-pass delta, rounded toward zero. */
static int o_delta(int X, int A, int B, int C, int D, int E, int F, int G, int H,
                   int strength, unsigned damping){
  int d =
      1 * o_constrain(A - X, strength, damping) +
      3 * o_constrain(B - X, strength, damping) +
      1 * o_constrain(C - X, strength, damping) +
      3 * o_constrain(D - X, strength, damping) +
      3 * o_constrain(E - X, strength, damping) +
      1 * o_constrain(F - X, strength, damping) +
      3 * o_constrain(G - X, strength, damping) +
      1 * o_constrain(H - X, strength, damping);
  return (8 + d - (d < 0)) >> 4;
}

int oracle_inner_blocks_per_row(const oracle_plane_t *pl){
  return (pl->width + pl->inner_bs - 1) / pl->inner_bs;
}
int oracle_filter_blocks_per_row(const oracle_plane_t *pl){
  return (pl->width + (1 << pl->fb_log2) - 1) >> pl->fb_log2;
}
int oracle_filter_block_count(const oracle_plane_t *pl){
  return oracle_filter_blocks_per_row(pl) *
         ((pl->height + (1 << pl->fb_log2) - 1) >> pl->fb_log2);
}
int oracle_inner_block_index(const oracle_plane_t *pl, int x, int y){
  int ibpr = oracle_inner_blocks_per_row(pl);
  return (y / pl->inner_bs) * ibpr + (x / pl->inner_bs);
}
int oracle_filter_block_index(const oracle_plane_t *pl, int x, int y){
  int fbpr = oracle_filter_blocks_per_row(pl);
  return (y >> pl->fb_log2) * fbpr + (x >> pl->fb_log2);
}

/*
 * Replicate the single deblock-grid entry clpf_frame() consults for an inner
 * block. sub = 0 for luma, 1 for 4:2:0 chroma. The plane width passed here is
 * the (already subsampled) chroma width for chroma planes.
 */
static int deblock_lookup_index(const oracle_plane_t *pl, int sub, int xpos, int ypos){
  int plane_w = pl->width;
  return (((ypos << sub) / ORACLE_MIN_PB_SIZE) * (plane_w / ORACLE_MIN_PB_SIZE)) +
         ((xpos << sub) / ORACLE_MIN_PB_SIZE);
}

void oracle_clpf_plane(const oracle_plane_t *pl,
                       const unsigned char *skip_inner,
                       const unsigned char *fb_enable,
                       int strength, unsigned damping,
                       int clamp_edges,
                       int *out){
  const int W = pl->width, H = pl->height;
  const int bs = pl->inner_bs;
  const int fb = 1 << pl->fb_log2;
  const int sub = (bs == 4); /* 4x4 inner blocks only occur on subsampled chroma */
  const int nfb_h = (W + fb - 1) / fb;
  const int nfb_v = (H + fb - 1) / fb;

  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++)
      out[y * pl->stride + x] = pl->px[y * pl->stride + x];

  for (int k = 0; k < nfb_v; k++){
    for (int l = 0; l < nfb_h; l++){
      const int xoff = l << pl->fb_log2;
      const int yoff = k << pl->fb_log2;

      /* Partial filter-block size at the right/bottom frame edge. */
      int h = o_min(H, (k + 1) << pl->fb_log2) & (fb - 1);
      int w = o_min(W, (l + 1) << pl->fb_log2) & (fb - 1);
      if (!h) h = fb;
      if (!w) w = fb;

      if (fb_enable && !fb_enable[k * nfb_h + l])
        continue; /* per-filter-block control bit disabled (luma only) */

      int nb_y = (h + bs - 1) / bs;
      int nb_x = (w + bs - 1) / bs;
      for (int m = 0; m < nb_y; m++){
        for (int n = 0; n < nb_x; n++){
          int xpos = xoff + n * bs;
          int ypos = yoff + m * bs;
          int sizex = o_min(W - xpos, bs);
          int sizey = o_min(H - ypos, bs);

          int didx = deblock_lookup_index(pl, sub, xpos, ypos);
          if (skip_inner && skip_inner[didx])
            continue; /* all-skip / skip inner block: production leaves it */

          /* Tile boundary flags, identical derivation to clpf_frame(). */
          int left_edge   = (xpos == 0);
          int top_edge    = (ypos == 0);
          int right_edge  = (xpos == W - sizex);
          int bottom_edge = (ypos == H - sizey);

          int xmin = xpos - 2, ymin = ypos - 2;
          int xmax = xpos + sizex + 1, ymax = ypos + sizey + 1;
          if (clamp_edges){
            if (left_edge)   xmin = 0;
            if (top_edge)    ymin = 0;
            if (right_edge)  xmax = W - 1;
            if (bottom_edge) ymax = H - 1;
          }

          for (int y = ypos; y < ypos + sizey; y++){
            for (int x = xpos; x < xpos + sizex; x++){
              int X  = pl->px[y * pl->stride + x];
              int A  = pl->px[o_max(ymin, y - 2) * pl->stride + x];
              int B  = pl->px[o_max(ymin, y - 1) * pl->stride + x];
              int C  = pl->px[y * pl->stride + o_max(xmin, x - 2)];
              int D  = pl->px[y * pl->stride + o_max(xmin, x - 1)];
              int E  = pl->px[y * pl->stride + o_min(xmax, x + 1)];
              int F  = pl->px[y * pl->stride + o_min(xmax, x + 2)];
              int G  = pl->px[o_min(ymax, y + 1) * pl->stride + x];
              int Hp = pl->px[o_min(ymax, y + 2) * pl->stride + x];
              out[y * pl->stride + x] =
                  X + o_delta(X, A, B, C, D, E, F, G, Hp, strength, damping);
            }
          }
        }
      }
    }
  }
}

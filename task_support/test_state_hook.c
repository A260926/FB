/*Integration validation for the geometry-aware MC hook in the shared
  encoder/decoder prediction entry od_state_pred_block_from_setup().

  It builds a real od_state (the same structure used by daala encoder and
  decoder contexts), assigns the PREV reference slot to an internal
  padded image filled with a known pattern and edge-extended with the
  library's own od_img_edge_ext(), then runs the shared block setup
  twice with identical motion vectors:
    1) legacy path: mc_ext_plane[] == NULL, internal padded reference;
    2) hooked path: mc_ext_plane[PREV][0] points at a bare 64x64 visible
       plane with a 9-byte-per-row inter-row padding stride and no ring.
  The final 64x64 prediction surfaces (blended through the same OBMC
  code used by encode.c/decode.c/mcenc.c) must be byte-identical across
  several per-vertex fractional vector sets, including corner vectors
  that touch all four edges.

  Build/run: task_support/run_state_hook.sh
*/

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/state.h"

#define SH_W 64
#define SH_H 64
#define SH_DST_STRIDE (SH_W + 4)
#define SH_BARE_STRIDE (SH_W + 9) /*inter-row padding on the external plane*/

static unsigned sh_pat(int x, int y, unsigned seed) {
  uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u
   + seed * 2246822519u + 0x9e3779b9u;
  h ^= h >> 13;
  h *= 1274126177u;
  h ^= h >> 16;
  return (unsigned)(h >> 24);
}

/*Set the four OBMC vertex grid points reached for vx=vy=0, oc=0, s=3,
  log_mvb_sz=3 (grid coordinates (0,0),(0,8),(8,8),(8,0)). Every other
  grid point is a valid zero vector so any stray indexing is harmless.*/
static void set_vertex_mvs(od_state *st, const int mv[4][2]) {
  int gy;
  int gx;
  for (gy = 0; gy <= st->nvmvbs; gy++) {
    for (gx = 0; gx <= st->nhmvbs; gx++) {
      od_mv_grid_pt *g = &st->mv_grid[gy][gx];
      g->mv[0] = 0;
      g->mv[1] = 0;
      g->mv1[0] = 0;
      g->mv1[1] = 0;
      g->valid = 1;
      g->ref = OD_FRAME_PREV;
    }
  }
  st->mv_grid[0][0].mv[0] = mv[0][0];
  st->mv_grid[0][0].mv[1] = mv[0][1];
  st->mv_grid[0][8].mv[0] = mv[1][0];
  st->mv_grid[0][8].mv[1] = mv[1][1];
  st->mv_grid[8][8].mv[0] = mv[2][0];
  st->mv_grid[8][8].mv[1] = mv[2][1];
  st->mv_grid[8][0].mv[0] = mv[3][0];
  st->mv_grid[8][0].mv[1] = mv[3][1];
}

static int compare_surfaces(const unsigned char *a,
 const unsigned char *b, int stride, const char *tag) {
  int y;
  int x;
  int shown = 0;
  for (y = 0; y < SH_H; y++) {
    for (x = 0; x < SH_W; x++) {
      if (a[y * stride + x] != b[y * stride + x]) {
        if (shown < 8) {
          printf("    mismatch %s at (%d,%d): legacy=%u hook=%u\n",
           tag, x, y, a[y * stride + x], b[y * stride + x]);
        }
        shown++;
      }
    }
  }
  if (shown) {
    printf("    %s: %d differing pixels\n", tag, shown);
    return 1;
  }
  return 0;
}

int main(void) {
  daala_info info;
  od_state st;
  unsigned char *dst_legacy;
  unsigned char *dst_hook;
  unsigned char *bare;
  od_mc_plane ext;
  int round;
  int bad = 0;
  /*Each round gives the four vertices distinct 1/8-pel vectors; the
    first round pushes toward the top-left, the second sweeps all four
    corners with mixed signs and phases.*/
  static const int rounds[][4][2] = {
    {
      {-13, -11}, {-5, -17}, {23, 21}, {19, -9}
    },
    {
      {-1, -1}, {7, -11}, {-11, 15}, {15, 7}
    }
  };

  printf("daala state-hook shared prediction integration\n");
  daala_info_init(&info);
  info.pic_width = SH_W;
  info.pic_height = SH_H;
  info.nplanes = 1;
  info.plane_info[0].xdec = 0;
  info.plane_info[0].ydec = 0;
  info.bitdepth_mode = OD_BITDEPTH_MODE_8;
  info.full_precision_references = 0;
  if (od_state_init(&st, &info) != OD_SUCCESS) {
    printf("FAIL: od_state_init returned error\n");
    return 1;
  }

  /*Prepare the legacy internal PREV reference slot with the same visible
    content the external plane will carry, then replicate its edges using
    the library's own padding routine.*/
  st.ref_imgi[OD_FRAME_PREV] = 0;
  {
    daala_image *rimg = &st.ref_imgs[0];
    daala_image_plane *ip = &rimg->planes[0];
    int y;
    int x;
    for (y = 0; y < SH_H; y++) {
      for (x = 0; x < SH_W; x++) {
        ip->data[y * ip->ystride + x] = (unsigned char)sh_pat(x, y, 77);
      }
    }
    od_img_edge_ext(rimg);
  }

  /*Prepare the caller-owned bare plane: real rectangle + row stride with
    inter-row padding and no edge ring.*/
  bare = (unsigned char *)malloc((size_t)SH_H * SH_BARE_STRIDE);
  memset(bare, 0xa5, (size_t)SH_H * SH_BARE_STRIDE);
  {
    int y;
    int x;
    for (y = 0; y < SH_H; y++) {
      for (x = 0; x < SH_W; x++) {
        bare[y * SH_BARE_STRIDE + x] =
         (unsigned char)sh_pat(x, y, 77);
      }
    }
  }
  memset(&ext, 0, sizeof(ext));
  ext.data = bare;
  ext.xstride = 1;
  ext.ystride = SH_BARE_STRIDE;
  ext.width = SH_W;
  ext.height = SH_H;
  ext.high_depth = 0;
  ext.edge_padded = 0;

  dst_legacy = (unsigned char *)calloc((size_t)SH_H * SH_DST_STRIDE, 1);
  dst_hook = (unsigned char *)calloc((size_t)SH_H * SH_DST_STRIDE, 1);

  for (round = 0; round < 2; round++) {
    char tag[32];
    snprintf(tag, sizeof(tag), "round %d", round + 1);
    printf("  %s: shared od_state_pred_block_from_setup\n", tag);
    set_vertex_mvs(&st, rounds[round]);

    /*Legacy: no external descriptor, internal padded reference.*/
    memset(dst_legacy, 0xcc, (size_t)SH_H * SH_DST_STRIDE);
    st.mc_ext_plane[OD_FRAME_PREV][0] = NULL;
    od_state_pred_block_from_setup(&st, dst_legacy, SH_DST_STRIDE, 0,
     0, 0, 0, 3, OD_LOG_MVB_DELTA0);

    /*Hooked: bare stride-padded plane through the geometry-aware path.*/
    memset(dst_hook, 0xdd, (size_t)SH_H * SH_DST_STRIDE);
    st.mc_ext_plane[OD_FRAME_PREV][0] = &ext;
    od_state_pred_block_from_setup(&st, dst_hook, SH_DST_STRIDE, 0,
     0, 0, 0, 3, OD_LOG_MVB_DELTA0);

    bad += compare_surfaces(dst_legacy, dst_hook, SH_DST_STRIDE, tag);
  }

  /*The default state (no hooks) must keep the legacy call working and
    deterministic after the struct/function changes.*/
  printf("  default state without hooks still uses the legacy path\n");
  st.mc_ext_plane[OD_FRAME_PREV][0] = NULL;
  set_vertex_mvs(&st, rounds[0]);
  memset(dst_legacy, 0, (size_t)SH_H * SH_DST_STRIDE);
  od_state_pred_block_from_setup(&st, dst_legacy, SH_DST_STRIDE, 0,
   0, 0, 0, 3, OD_LOG_MVB_DELTA0);
  {
    unsigned char *again = (unsigned char *)calloc((size_t)SH_H *
     SH_DST_STRIDE, 1);
    od_state_pred_block_from_setup(&st, again, SH_DST_STRIDE, 0,
     0, 0, 0, 3, OD_LOG_MVB_DELTA0);
    if (memcmp(again, dst_legacy, (size_t)SH_H * SH_DST_STRIDE) != 0) {
      printf("    FAIL: repeated legacy prediction not deterministic\n");
      bad++;
    }
    free(again);
  }

  free(dst_legacy);
  free(dst_hook);
  free(bare);
  od_state_clear(&st);

  if (bad == 0) {
    puts("STATE HOOK TESTS PASSED: hooked bare plane matches the library "
     "padded reference through the shared enc/dec prediction entry");
    return 0;
  }
  printf("STATE HOOK TESTS FAILED (%d surfaces)\n", bad);
  return 1;
}

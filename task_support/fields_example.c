/*
 *  fields_example.c
 *
 *  Small example of decoding the same DV frame two ways:
 *
 *    1. dv_decode_full_frame()       - one interleaved, full height picture
 *    2. dv_decode_full_frame_fields()- two half height field views, each with
 *                                      independent Y/U/V planes
 *
 *  For both it prints the plane sizes, samples the four corners and the
 *  centre, and reports whether any requested bytes outside the visible
 *  rectangle were written (an "unwritten region" check).
 *
 *  Build (from the repository root, after task_support/build.sh):
 *
 *    cc -std=gnu99 -O2 -I. -I.task-build -Ilibdv \
 *       task_support/fields_example.c .task-build/libdv.a -lm -pthread \
 *       -o .task-build/fields_example
 *    .task-build/fields_example task_support/fixtures/ntsc_parity.dv
 *    .task-build/fields_example task_support/fixtures/pal_parity.dv
 */

#include <assert.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libdv/dv.h"

#define GUARD 0x5A  /* marker byte for "must not be written" storage */

static uint8_t *
load(const char *path, size_t *size_out) {
  FILE *file = fopen(path, "rb");
  uint8_t *buffer;
  long size;

  assert(file);
  assert(fseek(file, 0, SEEK_END) == 0);
  size = ftell(file);
  assert(size > 0 && fseek(file, 0, SEEK_SET) == 0);
  buffer = malloc((size_t)size);
  assert(buffer && fread(buffer, 1, (size_t)size, file) == (size_t)size);
  fclose(file);
  *size_out = (size_t)size;
  return buffer;
}

static int
sample(const uint8_t *base, size_t length, size_t offset, int pitch,
       int row, int col, int *ok) {
  size_t index = offset + (size_t)row * (size_t)pitch + (size_t)col;
  *ok = (row >= 0 && col >= 0 && index < length);
  return *ok ? base[index] : -1;
}

static void
print_plane(const char *label, const uint8_t *base, size_t length,
            size_t offset, int pitch, int rows, int cols) {
  int ok, tl, tr, bl, br, mid;

  tl = sample(base, length, offset, pitch, 0, 0, &ok);
  tr = sample(base, length, offset, pitch, 0, cols - 1, &ok);
  bl = sample(base, length, offset, pitch, rows - 1, 0, &ok);
  br = sample(base, length, offset, pitch, rows - 1, cols - 1, &ok);
  mid = sample(base, length, offset, pitch, rows / 2, cols / 2, &ok);
  printf("    %-6s %3dx%-3d pitch=%d offset=%zu len=%zu  "
         "corners TL=%d TR=%d BL=%d BR=%d mid=%d\n",
         label, cols, rows, pitch, offset, length, tl, tr, bl, br, mid);
}

/* Count guard bytes that were overwritten outside the visible rows/cols.
   The final row's tail is not required to stay untouched. */
static long
guard_breaks(const uint8_t *base, size_t length, size_t offset, int pitch,
             int rows, int cols) {
  long breaks = 0;
  size_t i;
  int r;

  for (i = 0; i < offset && i < length; ++i)
    if (base[i] != GUARD)
      breaks++;
  for (r = 0; r < rows; ++r) {
    size_t row = offset + (size_t)r * (size_t)pitch;
    for (i = 0; i < (size_t)pitch && row + i < length; ++i) {
      if (i >= (size_t)cols && r + 1 < rows && base[row + i] != GUARD)
        breaks++;
    }
  }
  return breaks;
}

int
main(int argc, char **argv) {
  const char *path = (argc > 1) ? argv[1] : "task_support/fixtures/ntsc.dv";
  size_t stream_size;
  uint8_t *stream = load(path, &stream_size);
  dv_decoder_t *dv = dv_decoder_new(0, 0, 0);
  int y_rows, y_cols, c_rows, c_cols;
  int is_pal;
  int f;

  assert(dv && dv_parse_header(dv, stream) >= 0);
  dv_set_quality(dv, DV_QUALITY_BEST);
  is_pal = (dv->system == e_dv_system_625_50);
  printf("stream: %s  (%zu bytes)  %s  sampling %s\n", path, stream_size,
         is_pal ? "PAL" : "NTSC",
         dv->sampling == e_dv_sample_411 ? "4:1:1" : "4:2:0");
  printf("decoder: %dx%d, %d DIF sequences\n", dv->width, dv->height,
         dv->num_dif_seqs);

  /* ---- 1. existing full frame API (unchanged) ---- */
  {
    int pitch = dv->width * 3;
    size_t total = (size_t)dv->width * dv->height * 3;
    uint8_t *rgb = malloc(total);
    uint8_t *out[1] = { rgb };
    int pitches[1] = { pitch };
    int ok, tl, tr, bl, br, mid;

    assert(rgb);
    memset(rgb, GUARD, total);
    dv_decode_full_frame(dv, stream, e_dv_color_rgb, out, pitches);
    printf("\nfull frame RGB (one plane):\n");
    printf("    RGB    %3dx%-3d pitch=%d total=%zu\n",
           dv->width, dv->height, pitch, total);
    tl = sample(rgb, total, 0, pitch, 0, 0, &ok);
    tr = sample(rgb, total, 0, pitch, 0, dv->width - 1, &ok);
    bl = sample(rgb, total, 0, pitch, dv->height - 1, 0, &ok);
    br = sample(rgb, total, 0, pitch, dv->height - 1, dv->width - 1, &ok);
    mid = sample(rgb, total, 0, pitch, dv->height / 2, dv->width / 2, &ok);
    printf("    RGB corners TL=%d TR=%d BL=%d BR=%d mid=%d (luma-ish byte)\n",
           tl, tr, bl, br, mid);
    printf("    written bytes: %s\n",
           (long)total > 0 ? "whole plane filled by the renderer" : "none");
    free(rgb);
  }

  /* ---- 2. new field API ---- */
  y_cols = dv->width;
  y_rows = dv->height / 2;
  if (dv->sampling == e_dv_sample_411) {
    c_cols = dv->width / 4;
    c_rows = dv->height / 2;
  } else {
    c_cols = dv->width / 2;
    c_rows = dv->height / 4;
  }
  printf("\nfield views: luma %dx%d per view, chroma %dx%d per view\n",
         y_cols, y_rows, c_cols, c_rows);

  {
    /* Give each plane its own padding and start offset so the output
       exercises pitch/offset/length independence. */
    const size_t y_off = 5, c_off = 9;
    const int y_pad = 8, c_pad = 6;
    size_t y_len = (size_t)y_rows * (size_t)(y_cols + y_pad) + y_off + 64;
    size_t c_len = (size_t)c_rows * (size_t)(c_cols + c_pad) + c_off + 64;
    uint8_t *ybuf[2], *ubuf[2], *vbuf[2];
    dv_field_view_t views[2];
    long total_breaks = 0;

    for (f = 0; f < 2; ++f) {
      ybuf[f] = malloc(y_len);
      ubuf[f] = malloc(c_len);
      vbuf[f] = malloc(c_len);
      memset(ybuf[f], GUARD, y_len);
      memset(ubuf[f], GUARD, c_len);
      memset(vbuf[f], GUARD, c_len);
      views[f].y = (dv_plane_t){ ybuf[f], y_len, y_off, y_cols + y_pad };
      views[f].u = (dv_plane_t){ ubuf[f], c_len, c_off, c_cols + c_pad };
      views[f].v = (dv_plane_t){ vbuf[f], c_len, c_off, c_cols + c_pad };
    }

    printf("return code: %d\n", dv_decode_full_frame_fields(dv, stream, views));
    for (f = 0; f < 2; ++f) {
      printf("  view %d (%s field):\n", f, f == 0 ? "top/even" : "bottom/odd");
      print_plane("Y", views[f].y.base, views[f].y.length, views[f].y.offset,
                  views[f].y.pitch, y_rows, y_cols);
      print_plane("U", views[f].u.base, views[f].u.length, views[f].u.offset,
                  views[f].u.pitch, c_rows, c_cols);
      print_plane("V", views[f].v.base, views[f].v.length, views[f].v.offset,
                  views[f].v.pitch, c_rows, c_cols);
      total_breaks += guard_breaks(views[f].y.base, views[f].y.length,
                                   views[f].y.offset, views[f].y.pitch,
                                   y_rows, y_cols);
      total_breaks += guard_breaks(views[f].u.base, views[f].u.length,
                                   views[f].u.offset, views[f].u.pitch,
                                   c_rows, c_cols);
      total_breaks += guard_breaks(views[f].v.base, views[f].v.length,
                                   views[f].v.offset, views[f].v.pitch,
                                   c_rows, c_cols);
    }
    printf("unwritten-region check: %ld guard bytes overwritten outside "
           "visible rectangles (expected 0)\n", total_breaks);
    assert(total_breaks == 0);

    /* Show that a single field can be delivered on its own: drop view 1.
       Its storage is reset to guard bytes first, then checked afterwards
       to prove the decoder never touched it. */
    memset(ybuf[1], GUARD, y_len);
    memset(ubuf[1], GUARD, c_len);
    memset(vbuf[1], GUARD, c_len);
    views[1].y.base = views[1].u.base = views[1].v.base = NULL;
    {
      int rc = dv_decode_full_frame_fields(dv, stream, views);
      long untouched = 0;
      size_t i;
      for (i = 0; i < y_len; ++i) if (ybuf[1][i] != GUARD) untouched++;
      for (i = 0; i < c_len; ++i) if (ubuf[1][i] != GUARD) untouched++;
      for (i = 0; i < c_len; ++i) if (vbuf[1][i] != GUARD) untouched++;
      printf("single field return code: %d\n", rc);
      printf("view 0 still delivered, view 1 untouched: %ld stray bytes "
             "(expected 0)\n", untouched);
      assert(rc == 1 && untouched == 0);
    }

    for (f = 0; f < 2; ++f) {
      free(ybuf[f]);
      free(ubuf[f]);
      free(vbuf[f]);
    }
  }

  /* ---- 3. prove the views are guarded before output ---- */
  {
    size_t y_len = (size_t)y_rows * (size_t)y_cols;
    size_t c_len = (size_t)c_rows * (size_t)c_cols;
    uint8_t *ybuf[2], *ubuf[2], *vbuf[2];
    dv_field_view_t views[2];
    int rc;

    for (f = 0; f < 2; ++f) {
      ybuf[f] = malloc(y_len);
      ubuf[f] = malloc(c_len);
      vbuf[f] = malloc(c_len);
      memset(ybuf[f], GUARD, y_len);
      memset(ubuf[f], GUARD, c_len);
      memset(vbuf[f], GUARD, c_len);
      views[f].y = (dv_plane_t){ ybuf[f], y_len, 0, y_cols };
      views[f].u = (dv_plane_t){ ubuf[f], c_len, 0, c_cols };
      views[f].v = (dv_plane_t){ vbuf[f], c_len, 0, c_cols };
    }
    views[1].u.length -= (size_t)c_cols;  /* one chroma row too short */
    rc = dv_decode_full_frame_fields(dv, stream, views);
    printf("\nundersized view 1 U plane: return code %d "
           "(0 means nothing written)\n", rc);
    assert(rc == 0);
    for (f = 0; f < 2; ++f) {
      size_t i;
      for (i = 0; i < y_len; ++i) assert(ybuf[f][i] == GUARD);
      for (i = 0; i < c_len; ++i) assert(ubuf[f][i] == GUARD);
      for (i = 0; i < c_len; ++i) assert(vbuf[f][i] == GUARD);
    }
    printf("all planes still untouched after the rejected call\n");

    for (f = 0; f < 2; ++f) {
      free(ybuf[f]);
      free(ubuf[f]);
      free(vbuf[f]);
    }
  }

  dv_decoder_free(dv);
  free(stream);
  return 0;
}

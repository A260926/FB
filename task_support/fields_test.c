/*
 *  fields_test.c
 *
 *  Exercises dv_decode_full_frame_fields() against dv_decode_full_frame().
 *
 *  The full frame decoder writes one interleaved picture.  The field
 *  decoder splits the same decoded lines into two half height views.
 *  This program decodes both ways and samples the full frame on the
 *  independent raster each view claims to describe, so a mis-mapped line,
 *  a double halved PAL chroma row or a misplaced right edge macroblock is
 *  caught rather than hidden by a constant fixture.
 *
 *  Covered:
 *    - NTSC 4:1:1 and PAL 4:2:0 native sampling layouts
 *    - pristine fixtures (constant picture) and generated line-parity
 *      fixtures (top and bottom field differ in colour)
 *    - per plane pitch, offset and length, including caller padding
 *    - single field delivery and luma-only delivery
 *    - all requested planes are validated before any output is written
 *
 *  Run from the repository root.
 */

#include <assert.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libdv/dv.h"

#define SENTINEL 0xA5

typedef struct {
  const char *path;
  int is_pal;
} fixture_t;

static const fixture_t fixtures[] = {
  { "task_support/fixtures/ntsc.dv",        0 },
  { "task_support/fixtures/pal.dv",         1 },
  { "task_support/fixtures/ntsc_parity.dv", 0 },
  { "task_support/fixtures/pal_parity.dv",  1 },
};

static uint8_t *
read_stream(const char *path, size_t size) {
  uint8_t *buffer = malloc(size);
  FILE *file = fopen(path, "rb");
  assert(buffer && file);
  assert(fread(buffer, 1, size, file) == size);
  assert(fgetc(file) == EOF);
  fclose(file);
  return buffer;
}

/* A padded plane: caller storage with a non-zero start offset and a
   pitch that is wider than the visible width. */
typedef struct {
  uint8_t *storage;
  size_t   storage_len;
  dv_plane_t plane;
} padded_plane_t;

static void
padded_plane_init(padded_plane_t *p, int rows, int cols, size_t offset, int pad) {
  p->storage_len = (size_t)rows * (size_t)(cols + pad) + offset + 64;
  p->storage = malloc(p->storage_len);
  memset(p->storage, SENTINEL, p->storage_len);
  p->plane.base = p->storage;
  p->plane.length = p->storage_len;
  p->plane.offset = offset;
  p->plane.pitch = cols + pad;
}

static void
padded_plane_free(padded_plane_t *p) {
  free(p->storage);
  p->storage = NULL;
}

/* Verify that no addressable byte before/after the visible rectangle was
   touched.  Caller padding between rows must also stay untouched, except
   the tail of the final row which the decoder is not required to pad.
 */
static long
padded_plane_violations(const padded_plane_t *p, int rows, int cols) {
  long bad = 0;
  size_t i;

  for (i = 0; i < p->plane.offset; ++i)
    if (p->storage[i] != SENTINEL)
      bad++;
  for (int r = 0; r < rows; ++r) {
    size_t row = p->plane.offset + (size_t)r * (size_t)p->plane.pitch;
    for (i = 0; i < (size_t)p->plane.pitch; ++i) {
      if (i < (size_t)cols) {
        if (p->storage[row + i] == SENTINEL)
          bad++;         /* visible sample left unwritten */
      } else if (r + 1 < rows) {
        if (p->storage[row + i] != SENTINEL)
          bad++;         /* horizontal padding clobbered */
      }
    }
  }
  return bad;
}

typedef struct {
  int width, height;
  int chroma_width, chroma_height, field_height;
  int sampling;
} layout_t;

static void
layout_of(const dv_decoder_t *dv, layout_t *l) {
  l->width = dv->width;
  l->height = dv->height;
  l->sampling = dv->sampling;
  l->field_height = dv->height / 2;
  if (dv->sampling == e_dv_sample_411) {
    l->chroma_width = dv->width / 4;    /* one sample per four luma columns */
    l->chroma_height = dv->height / 2;  /* chroma is not halved vertically */
  } else {
    l->chroma_width = dv->width / 2;
    l->chroma_height = dv->height / 4;  /* 4:2:0 already halved vertically */
  }
}

/* Allocate both views for the given decoder, full planes. */
static void
views_alloc(dv_field_view_t views[2], padded_plane_t y[2], padded_plane_t u[2],
            padded_plane_t v[2], const layout_t *l) {
  int f;
  for (f = 0; f < 2; ++f) {
    padded_plane_init(&y[f], l->field_height, l->width, 3, 7);
    padded_plane_init(&u[f], l->chroma_height, l->chroma_width, 11, 5);
    padded_plane_init(&v[f], l->chroma_height, l->chroma_width, 13, 5);
    views[f].y = y[f].plane;
    views[f].u = u[f].plane;
    views[f].v = v[f].plane;
  }
}

static void
views_free(padded_plane_t y[2], padded_plane_t u[2], padded_plane_t v[2]) {
  int f;
  for (f = 0; f < 2; ++f) {
    padded_plane_free(&y[f]);
    padded_plane_free(&u[f]);
    padded_plane_free(&v[f]);
  }
}

/*
 * Compare the visible samples of both views to the full frame.
 *
 * Luma: display line 2r+f of the full frame is row r of view f.
 *
 * Chroma uses the native sampling raster:
 *   - NTSC 4:1:1: chroma is not vertically subsampled.  Full-frame chroma
 *     for display line 2r+f is sample x at byte 8x (4:1 duplicated into
 *     YUY2), and view f row r corresponds to display line 2r+f.
 *   - PAL 4:2:0: chroma is field based and vertically halved.  One chroma
 *     row covers two luma lines of the same field.  Chroma row r of view f
 *     is full chroma row 2r+f, shown on display lines 4*(2r+f)+f and
 *     4*(2r+f)+f+2.  It is the chroma grid that is halved, not the luma
 *     coordinate.
 *
 * The full frame renderer repeats a chroma sample vertically according to
 * its native grid.  The reference display line for view f, chroma row r is:
 *   - 4:1:1: 2r+f   (one chroma row per display line)
 *   - 4:2:0: 4r+f   (the first display line of chroma row 2r+f, shown also
 *                   on the next same-field line 4r+f+2)
 * The comparison can be exact (no rounding slack).
 */
static void
compare_against_full_frame(const char *name, const dv_decoder_t *dv,
                           const uint8_t *full, int full_pitch,
                           const layout_t *l,
                           padded_plane_t y[2], padded_plane_t u[2],
                           padded_plane_t v[2], int use_field[2]) {
  int f, r, x, max_dy = 0, max_dc = 0;
  long bad_y = 0, bad_c = 0;

  for (f = 0; f < 2; ++f) {
    if (!use_field[f])
      continue;
    for (r = 0; r < l->field_height; ++r) {
      int line = 2 * r + f;
      const uint8_t *row = full + (size_t)line * (size_t)full_pitch;
      for (x = 0; x < l->width; ++x) {
        int got = y[f].storage[y[f].plane.offset + (size_t)r * y[f].plane.pitch + x];
        int ref = row[x * 2];
        int d = abs(got - ref);
        if (d > max_dy) max_dy = d;
        if (d > 1) bad_y++;
      }
    }
    for (r = 0; r < l->chroma_height; ++r) {
      int line = (l->sampling == e_dv_sample_411) ? (2 * r + f) : (4 * r + f);
      const uint8_t *row = full + (size_t)line * (size_t)full_pitch;
      int stride = (l->sampling == e_dv_sample_411) ? 8 : 4;
      for (x = 0; x < l->chroma_width; ++x) {
        int gu = u[f].storage[u[f].plane.offset + (size_t)r * u[f].plane.pitch + x];
        int gv = v[f].storage[v[f].plane.offset + (size_t)r * v[f].plane.pitch + x];
        int ru = row[x * stride + 1];
        int rv = row[x * stride + 3];
        int du = abs(gu - ru), dv = abs(gv - rv);
        if (du > max_dc) max_dc = du;
        if (dv > max_dc) max_dc = dv;
        if (du > 0 || dv > 0) {
          if (bad_c < 4)
            printf("    %s field %d chroma r=%d x=%d got=(%d,%d) full=(%d,%d)\n",
                   name, f, r, x, gu, gv, ru, rv);
          bad_c++;
        }
      }
    }
  }
  printf("  %-12s luma max delta %d (%ld bad)  chroma max delta %d (%ld bad)\n",
         name, max_dy, bad_y, max_dc, bad_c);
  assert(max_dy == 0 && bad_y == 0);
  assert(max_dc == 0 && bad_c == 0);
}

/* True when the whole caller buffer is still the sentinel, i.e. the
   decoder never touched this plane. */
static int
padded_plane_untouched(const padded_plane_t *p) {
  size_t i;
  for (i = 0; i < p->storage_len; ++i)
    if (p->storage[i] != SENTINEL)
      return 0;
  return 1;
}

/* Full fixture comparison, with padding and non-zero plane offsets. */
static void
test_both_fields(const fixture_t *fx) {
  size_t stream_size = fx->is_pal ? 144000 : 120000;
  uint8_t *stream = read_stream(fx->path, stream_size);
  dv_decoder_t *dv = dv_decoder_new(0, 0, 0);
  layout_t l;
  uint8_t *full;
  int full_pitch;
  dv_field_view_t views[2];
  padded_plane_t y[2], u[2], v[2];
  int f;

  assert(dv && dv_parse_header(dv, stream) >= 0);
  dv_set_quality(dv, DV_QUALITY_BEST);
  layout_of(dv, &l);
  printf("%s: %s %dx%d, sampling %s, plane %dx%d luma %dx%d chroma\n",
         fx->path, fx->is_pal ? "PAL" : "NTSC", l.height, l.width,
         l.sampling == e_dv_sample_411 ? "4:1:1" : "4:2:0",
         l.field_height, l.width, l.chroma_height, l.chroma_width);

  full = calloc((size_t)l.width * l.height * 2, 1);
  assert(full);
  {
    uint8_t *out[1] = { full };
    int pitch[1] = { l.width * 2 };
    full_pitch = pitch[0];
    dv_decode_full_frame(dv, stream, e_dv_color_yuv, out, pitch);
  }

  views_alloc(views, y, u, v, &l);
  assert(dv_decode_full_frame_fields(dv, stream, views) == 1);
  compare_against_full_frame(fx->path, dv, full, full_pitch, &l, y, u, v,
                             (int[]){1, 1});
  for (f = 0; f < 2; ++f) {
    assert(padded_plane_violations(&y[f], l.field_height, l.width) == 0);
    assert(padded_plane_violations(&u[f], l.chroma_height, l.chroma_width) == 0);
    assert(padded_plane_violations(&v[f], l.chroma_height, l.chroma_width) == 0);
  }
  views_free(y, u, v);
  free(full);
  dv_decoder_free(dv);
  free(stream);
}

/* A clip whose two fields differ in colour must produce visibly different
   chroma in the two views; this catches a field split that is not applied
   at all. */
static void
test_field_separation(const fixture_t *fx) {
  size_t stream_size = fx->is_pal ? 144000 : 120000;
  uint8_t *stream = read_stream(fx->path, stream_size);
  dv_decoder_t *dv = dv_decoder_new(0, 0, 0);
  layout_t l;
  dv_field_view_t views[2];
  padded_plane_t y[2], u[2], v[2];
  int diff_u, diff_v, r, x;

  assert(dv && dv_parse_header(dv, stream) >= 0);
  dv_set_quality(dv, DV_QUALITY_BEST);
  layout_of(dv, &l);
  views_alloc(views, y, u, v, &l);
  assert(dv_decode_full_frame_fields(dv, stream, views) == 1);

  /* Every sample is compared; the point is that the split is applied and
     the two views are not the same plane, not that the fields are far
     apart in value. */
  diff_u = diff_v = 0;
  for (r = 0; r < l.chroma_height; ++r) {
    for (x = 0; x < l.chroma_width; ++x) {
      int u0 = u[0].storage[u[0].plane.offset + (size_t)r * u[0].plane.pitch + x];
      int u1 = u[1].storage[u[1].plane.offset + (size_t)r * u[1].plane.pitch + x];
      int v0 = v[0].storage[v[0].plane.offset + (size_t)r * v[0].plane.pitch + x];
      int v1 = v[1].storage[v[1].plane.offset + (size_t)r * v[1].plane.pitch + x];
      if (abs(u0 - u1) >= 1) diff_u++;
      if (abs(v0 - v1) >= 1) diff_v++;
    }
  }
  printf("  field separation: %d differing U samples, %d differing V samples\n",
         diff_u, diff_v);
  assert(diff_u > 0 || diff_v > 0);

  views_free(y, u, v);
  dv_decoder_free(dv);
  free(stream);
}

/* Only one field requested: the other field's planes stay untouched and the
   delivered field still matches the full frame. */
static void
test_single_field(const fixture_t *fx) {
  size_t stream_size = fx->is_pal ? 144000 : 120000;
  uint8_t *stream = read_stream(fx->path, stream_size);
  dv_decoder_t *dv = dv_decoder_new(0, 0, 0);
  layout_t l;
  uint8_t *full;
  int full_pitch;
  dv_field_view_t views[2];
  padded_plane_t y[2], u[2], v[2];
  long untouched;

  assert(dv && dv_parse_header(dv, stream) >= 0);
  dv_set_quality(dv, DV_QUALITY_BEST);
  layout_of(dv, &l);

  full = calloc((size_t)l.width * l.height * 2, 1);
  assert(full);
  {
    uint8_t *out[1] = { full };
    int pitch[1] = { l.width * 2 };
    full_pitch = pitch[0];
    dv_decode_full_frame(dv, stream, e_dv_color_yuv, out, pitch);
  }

  views_alloc(views, y, u, v, &l);
  /* Drop the bottom field entirely. */
  views[1].y.base = NULL;
  views[1].u.base = NULL;
  views[1].v.base = NULL;
  assert(dv_decode_full_frame_fields(dv, stream, views) == 1);
  compare_against_full_frame(fx->path, dv, full, full_pitch, &l, y, u, v,
                             (int[]){1, 0});
  untouched = padded_plane_untouched(&y[1])
            + padded_plane_untouched(&u[1])
            + padded_plane_untouched(&v[1]);
  assert(untouched == 3);
  views_free(y, u, v);
  free(full);
  dv_decoder_free(dv);
  free(stream);
}

/* Luma-only delivery (chroma planes absent) is covered inline in main(). */

/* An undersized chroma plane in one view must abort before writing anything,
   so the other field (and that field's luma) is not left half decoded. */
static void
test_atomic_validation(const fixture_t *fx) {
  size_t stream_size = fx->is_pal ? 144000 : 120000;
  uint8_t *stream = read_stream(fx->path, stream_size);
  dv_decoder_t *dv = dv_decoder_new(0, 0, 0);
  layout_t l;
  dv_field_view_t views[2];
  padded_plane_t y[2], u[2], v[2];
  int f;

  assert(dv && dv_parse_header(dv, stream) >= 0);
  dv_set_quality(dv, DV_QUALITY_BEST);
  layout_of(dv, &l);
  views_alloc(views, y, u, v, &l);

  /* Make the bottom field's chroma one row short.  The luma plane is
     fine, so a naive decoder would write the top field and part of the
     bottom field before failing. */
  views[1].u.length -= (size_t)u[1].plane.pitch;
  printf("  undersized view 1 U plane rejected: rc=%d\n",
         dv_decode_full_frame_fields(dv, stream, views));
  assert(dv_decode_full_frame_fields(dv, stream, views) == 0);

  for (f = 0; f < 2; ++f) {
    assert(padded_plane_untouched(&y[f]));
    assert(padded_plane_untouched(&u[f]));
    assert(padded_plane_untouched(&v[f]));
  }

  views_free(y, u, v);
  dv_decoder_free(dv);
  free(stream);
}

int main(void) {
  size_t i;

  for (i = 0; i < sizeof(fixtures) / sizeof(fixtures[0]); ++i) {
    dv_field_view_t views[2];
    padded_plane_t y[2], u[2], v[2];
    layout_t l;
    uint8_t *stream;
    dv_decoder_t *dv;

    printf("[%zu]\n", i);
    test_both_fields(&fixtures[i]);
    test_single_field(&fixtures[i]);
    test_atomic_validation(&fixtures[i]);

    /* Field separation only makes sense for the line-parity fixtures. */
    if (strstr(fixtures[i].path, "parity")) {
      test_field_separation(&fixtures[i]);
    }

    /* Luma-only decode. */
    stream = read_stream(fixtures[i].path,
                         fixtures[i].is_pal ? 144000 : 120000);
    dv = dv_decoder_new(0, 0, 0);
    assert(dv && dv_parse_header(dv, stream) >= 0);
    dv_set_quality(dv, DV_QUALITY_BEST);
    layout_of(dv, &l);
    views_alloc(views, y, u, v, &l);
    views[0].u.base = views[0].v.base = NULL;
    views[1].u.base = views[1].v.base = NULL;
    assert(dv_decode_full_frame_fields(dv, stream, views) == 1);
    assert(padded_plane_violations(&y[0], l.field_height, l.width) == 0);
    assert(padded_plane_violations(&y[1], l.field_height, l.width) == 0);
    assert(padded_plane_untouched(&u[0]));
    assert(padded_plane_untouched(&u[1]));
    assert(padded_plane_untouched(&v[0]));
    assert(padded_plane_untouched(&v[1]));
    views_free(y, u, v);
    dv_decoder_free(dv);
    free(stream);
  }

  /* A second call on the same decoder must reproduce identical output; the
     decoder has no state that depends on which fields were requested. */
  {
    const fixture_t *fx = &fixtures[0];
    size_t stream_size = 120000;
    uint8_t *stream = read_stream(fx->path, stream_size);
    dv_decoder_t *dv = dv_decoder_new(0, 0, 0);
    layout_t l;
    dv_field_view_t views[2];
    padded_plane_t y[2], u[2], v[2], y2[2], u2[2], v2[2];
    int f;

    assert(dv && dv_parse_header(dv, stream) >= 0);
    dv_set_quality(dv, DV_QUALITY_BEST);
    layout_of(dv, &l);
    views_alloc(views, y, u, v, &l);
    assert(dv_decode_full_frame_fields(dv, stream, views) == 1);
    views_alloc(views, y2, u2, v2, &l);
    assert(dv_decode_full_frame_fields(dv, stream, views) == 1);
    for (f = 0; f < 2; ++f) {
      size_t n = y[f].storage_len;
      assert(memcmp(y[f].storage, y2[f].storage, n) == 0);
      n = u[f].storage_len;
      assert(memcmp(u[f].storage, u2[f].storage, n) == 0);
      assert(memcmp(v[f].storage, v2[f].storage, n) == 0);
    }
    views_free(y, u, v);
    views_free(y2, u2, v2);
    dv_decoder_free(dv);
    free(stream);
  }

  printf("FIELD_API_TESTS_OK\n");
  return 0;
}

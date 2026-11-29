/*****************************************************************************
 * ROI rate control example for Kvazaar.
 *
 * Generates an I420 sequence in memory (a moving textured band next to a
 * static area), attaches a per-frame changing ROI delta QP map, encodes it
 * with the optional roi-rc mode through the real library, and writes:
 *   - the HEVC bitstream to roi_rc_example.hevc
 *   - the encoder reconstruction (planar I420) to roi_rc_example_rec.yuv
 *
 * Build (after building the static library with CMake):
 *   cc -std=c99 -Isrc examples/roi_rc_example.c \
 *      devcheck/build/libkvazaar.a -lm -lpthread -o roi_rc_example
 *
 * Run:
 *   ./roi_rc_example [hevc_output] [recon_output]
 ****************************************************************************/

#include "kvazaar.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WIDTH 256
#define HEIGHT 128
#define FRAMES 16
#define ROI_COLS 4
#define ROI_ROWS 2

#define CHECK(cond) do { \
  if (!(cond)) { \
    fprintf(stderr, "example failed at line %d: %s\n", __LINE__, #cond); \
    return 1; \
  } \
} while (0)

static void make_i420_frame(kvz_picture *pic, int n)
{
  /* Luma: a moving textured band on the left, a flat/static area right. */
  for (int y = 0; y < HEIGHT; y++) {
    for (int x = 0; x < WIDTH; x++) {
      uint8_t v;
      if (x < WIDTH / 2) {
        v = (uint8_t)(16 + ((x * 7 + n * 13 + (y << 2) + (x * y % 53)) % 220));
      } else {
        v = (uint8_t)(16 + ((x * 3 + y * 5) % 220));
      }
      pic->y[y * pic->stride + x] = v;
    }
  }

  /* Chroma planes are half width/height in I420. */
  for (int y = 0; y < HEIGHT / 2; y++) {
    for (int x = 0; x < WIDTH / 2; x++) {
      pic->u[y * pic->stride_c + x] = (uint8_t)(96 + (n % 16));
      pic->v[y * pic->stride_c + x] = 144;
    }
  }
}

/*
 * Build a map that changes every frame: a "face" band (negative delta, i.e.
 * more bits) sweeps across the columns while a "text" column keeps a fixed
 * positive delta (fewer bits). Negative delta allocates more bits in
 * roi-rc mode; positive delta allocates fewer.
 */
static int make_roi(kvz_picture *pic, int n)
{
  int8_t *map = malloc((size_t)ROI_COLS * ROI_ROWS);
  if (!map) return 0;
  int face_col = n % ROI_COLS;
  for (int j = 0; j < ROI_ROWS; j++) {
    for (int i = 0; i < ROI_COLS; i++) {
      int8_t d;
      if (i == face_col) {
        d = -6;                       /* face: spend more bits */
      } else if (i == ROI_COLS - 1) {
        d = 4;                        /* text/background: spend fewer */
      } else {
        d = 0;
      }
      map[j * ROI_COLS + i] = d;
    }
  }
  pic->roi.width = ROI_COLS;
  pic->roi.height = ROI_ROWS;
  pic->roi.roi_array = map;
  return 1;
}

static int write_chunks(FILE *out, kvz_data_chunk *chunks)
{
  for (kvz_data_chunk *c = chunks; c; c = c->next) {
    if (fwrite(c->data, 1, c->len, out) != c->len) return 0;
  }
  return 1;
}

static int write_recon_i420(FILE *out, const kvz_picture *rec)
{
  for (int y = 0; y < HEIGHT; y++) {
    if (fwrite(rec->y + y * rec->stride, 1, WIDTH, out) != (size_t)WIDTH) {
      return 0;
    }
  }
  for (int y = 0; y < HEIGHT / 2; y++) {
    if (fwrite(rec->u + y * rec->stride_c, 1, WIDTH / 2, out) !=
        (size_t)(WIDTH / 2)) {
      return 0;
    }
  }
  for (int y = 0; y < HEIGHT / 2; y++) {
    if (fwrite(rec->v + y * rec->stride_c, 1, WIDTH / 2, out) !=
        (size_t)(WIDTH / 2)) {
      return 0;
    }
  }
  return 1;
}

int main(int argc, char **argv)
{
  const char *hevc_path = argc > 1 ? argv[1] : "roi_rc_example.hevc";
  const char *rec_path = argc > 2 ? argv[2] : "roi_rc_example_rec.yuv";

  const kvz_api *api = kvz_api_get(8);
  CHECK(api);

  kvz_config *cfg = api->config_alloc();
  CHECK(cfg && api->config_init(cfg));
  cfg->width = WIDTH;
  cfg->height = HEIGHT;

  CHECK(api->config_parse(cfg, "preset", "ultrafast"));
  CHECK(api->config_parse(cfg, "gop", "0"));
  CHECK(api->config_parse(cfg, "threads", "1"));
  CHECK(api->config_parse(cfg, "owf", "0"));
  CHECK(api->config_parse(cfg, "wpp", "0"));
  /* roi-rc requires a positive bitrate and rc-algorithm=lambda. */
  CHECK(api->config_parse(cfg, "bitrate", "400000"));
  CHECK(api->config_parse(cfg, "rc-algorithm", "lambda"));
  CHECK(api->config_parse(cfg, "roi-rc", "1"));

  kvz_encoder *enc = api->encoder_open(cfg);
  CHECK(enc);
  api->config_destroy(cfg);

  FILE *hevc = fopen(hevc_path, "wb");
  FILE *recfile = fopen(rec_path, "wb");
  CHECK(hevc && recfile);

  uint64_t total_bytes = 0;
  int frames_out = 0;

  /* Feed FRAMES pictures, then flush with NULL input. */
  for (int n = 0; n < FRAMES + 2; n++) {
    kvz_picture *in = NULL;
    if (n < FRAMES) {
      in = api->picture_alloc(WIDTH, HEIGHT);
      CHECK(in);
      in->pts = n;
      make_i420_frame(in, n);
      CHECK(make_roi(in, n));
    }

    kvz_picture *rec = NULL;
    kvz_picture *src = NULL;
    kvz_data_chunk *chunks = NULL;
    uint32_t len = 0;
    CHECK(api->encoder_encode(enc, in, &chunks, &len, &rec, &src, NULL));

    CHECK(write_chunks(hevc, chunks));
    total_bytes += len;

    if (rec) {
      CHECK(write_recon_i420(recfile, rec));
      frames_out++;
    }

    api->chunk_free(chunks);
    api->picture_free(rec);
    api->picture_free(src);
    api->picture_free(in); /* also frees the per-frame ROI array */

    if (n >= FRAMES && !len) break;
  }

  fclose(hevc);
  fclose(recfile);
  api->encoder_close(enc);

  printf("wrote %d frames, %llu HEVC bytes to %s, reconstruction to %s\n",
         frames_out, (unsigned long long)total_bytes, hevc_path, rec_path);
  printf("note: the ROI budget is a planning target, not a cap on the "
         "bits a CTU actually spends.\n");
  return 0;
}

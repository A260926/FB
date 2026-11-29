/*****************************************************************************
 * This file is part of Kvazaar HEVC encoder.
 *
 * Example: ROI-aware rate control (roi-rc) through the library API.
 *
 * The program generates a deterministic I420 sequence whose ROI map changes
 * every frame, encodes it with the roi-rc mode enabled, and writes both the
 * HEVC bitstream and the reconstructed frames. It is a stand-alone example
 * that links against the kvazaar library (see examples/README.md).
 ****************************************************************************/

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kvazaar.h"

#define SRC_WIDTH  192
#define SRC_HEIGHT 136
#define NUM_FRAMES 24
#define BITRATE    180000

static const kvz_api *api;

#define CHECK(cond, ...) do { \
  if (!(cond)) { \
    fprintf(stderr, "roi_rc_example: "); \
    fprintf(stderr, __VA_ARGS__); \
    fprintf(stderr, "\n"); \
    exit(1); \
  } \
} while (0)

static void set_option(kvz_config *cfg, const char *name, const char *value)
{
  CHECK(api->config_parse(cfg, name, value),
        "could not set config option %s=%s", name, value ? value : "(null)");
}

/* Generate a moving texture so the encoder has something to code. */
static void make_frame(kvz_picture *pic, int frame)
{
  for (int y = 0; y < SRC_HEIGHT; y++) {
    for (int x = 0; x < SRC_WIDTH; x++) {
      int value = (x * 13 + y * 7 + frame * 19 + (x * y) % 59) % 220;
      pic->y[y * pic->stride + x] = (uint8_t)(16 + value);
    }
  }
  for (int y = 0; y < SRC_HEIGHT / 2; y++) {
    for (int x = 0; x < SRC_WIDTH / 2; x++) {
      pic->u[y * pic->stride / 2 + x] = (uint8_t)(96 + (frame % 16));
      pic->v[y * pic->stride / 2 + x] = 144;
    }
  }
}

/* A 5x3 ROI delta QP map that changes per frame: a face-like region gets a
 * negative delta (more bits) and the surroundings positive (fewer bits). */
static void make_roi(kvz_picture *pic, int frame)
{
  const int width = 5;
  const int height = 3;
  static const int8_t base[15] = {
    -6, -6,  0,  6,  6,
    -6, -9,  0,  6,  6,
    -6, -6,  0,  6,  6,
  };
  pic->roi.width = width;
  pic->roi.height = height;
  pic->roi.roi_array = malloc(sizeof(int8_t) * width * height);
  CHECK(pic->roi.roi_array, "out of memory for ROI map");
  for (int i = 0; i < width * height; i++) {
    /* Shift the emphasized column with the frame index. */
    int column = (i % width + frame) % width;
    int emphasis = (column == 1) ? -3 : ((column == 0 || column == 2) ? 0 : 3);
    int value = base[i] + emphasis;
    if (value < -51) value = -51;
    if (value > 51) value = 51;
    pic->roi.roi_array[i] = (int8_t)value;
  }
}

int main(int argc, char **argv)
{
  const char *hevc_path = "roi_rc_out.hevc";
  const char *rec_path = "roi_rc_rec.yuv";
  if (argc > 1) hevc_path = argv[1];
  if (argc > 2) rec_path = argv[2];

  api = kvz_api_get(8);
  CHECK(api, "kvz_api_get failed");

  kvz_config *cfg = api->config_alloc();
  CHECK(cfg && api->config_init(cfg), "could not create config");

  cfg->width = SRC_WIDTH;
  cfg->height = SRC_HEIGHT;
  set_option(cfg, "preset", "ultrafast");
  set_option(cfg, "gop", "8");
  set_option(cfg, "bitrate", "180000");
  set_option(cfg, "rc-algorithm", "lambda");
  /* This is the option under test. */
  set_option(cfg, "roi-rc", "true");

  kvz_encoder *enc = api->encoder_open(cfg);
  CHECK(enc, "encoder_open failed (roi-rc needs bitrate > 0 and lambda RC)");

  FILE *hevc = fopen(hevc_path, "wb");
  CHECK(hevc, "could not open %s", hevc_path);
  FILE *rec = fopen(rec_path, "wb");
  CHECK(rec, "could not open %s", rec_path);

  int fed = 0;
  int written = 0;
  int flush = 0;
  while (1) {
    kvz_picture *in = NULL;
    kvz_picture *out = NULL;
    kvz_picture *src = NULL;
    kvz_data_chunk *chunks = NULL;
    uint32_t len = 0;

    if (fed < NUM_FRAMES) {
      in = api->picture_alloc(SRC_WIDTH, SRC_HEIGHT);
      CHECK(in, "picture_alloc failed");
      in->pts = fed;
      make_frame(in, fed);
      make_roi(in, fed);
      fed++;
    } else {
      flush++;
    }

    CHECK(api->encoder_encode(enc, in, &chunks, &len, &out, &src, NULL),
          "encoder_encode failed");

    for (kvz_data_chunk *chunk = chunks; chunk; chunk = chunk->next) {
      CHECK(fwrite(chunk->data, 1, chunk->len, hevc) == chunk->len,
            "writing HEVC output failed");
    }

    if (out) {
      /* Write I420 reconstruction. */
      for (int y = 0; y < SRC_HEIGHT; y++) {
        CHECK(fwrite(out->y + y * out->stride, 1, SRC_WIDTH, rec) == SRC_WIDTH,
              "writing reconstruction luma failed");
      }
      for (int y = 0; y < SRC_HEIGHT / 2; y++) {
        CHECK(fwrite(out->u + y * out->stride / 2, 1, SRC_WIDTH / 2, rec) ==
                (size_t)(SRC_WIDTH / 2), "writing reconstruction U failed");
      }
      for (int y = 0; y < SRC_HEIGHT / 2; y++) {
        CHECK(fwrite(out->v + y * out->stride / 2, 1, SRC_WIDTH / 2, rec) ==
                (size_t)(SRC_WIDTH / 2), "writing reconstruction V failed");
      }
      written++;
    }

    api->chunk_free(chunks);
    api->picture_free(out);
    api->picture_free(src);
    api->picture_free(in);

    if (len == 0 && flush > 0) break;
    if (flush > 32) CHECK(0, "flush did not terminate");
  }

  CHECK(fclose(hevc) == 0, "closing HEVC output failed");
  CHECK(fclose(rec) == 0, "closing reconstruction failed");
  CHECK(written == NUM_FRAMES, "only %d frames were reconstructed", written);

  api->encoder_close(enc);
  api->config_destroy(cfg);

  printf("Encoded %d frames to %s and %s\n", written, hevc_path, rec_path);
  printf("Note: the roi-rc budget is a planning target, not a per-CTU bit cap.\n");
  return 0;
}

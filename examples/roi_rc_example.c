/*****************************************************************************
 * examples/roi_rc_example.c
 *
 * Minimal, dependency-free C example for the optional Kvazaar --roi-rc mode.
 *
 * It generates a small I420 sequence in memory (a static gradient background
 * with a moving high-frequency "face/text" block), builds a per-frame changing
 * ROI delta-offset map, encodes the sequence through the real libkvazaar API
 * with roi-rc enabled (positive bitrate + rc-algorithm=lambda), and writes:
 *   - the HEVC bitstream to <out_hevc>
 *   - the reconstructed I420 frames to <out_rec_yuv>
 *   - the generated source I420 frames to <out_src_yuv> (for comparison)
 *
 * Build against the static library produced by devcheck/build.sh:
 *   cc -std=c99 -Isrc examples/roi_rc_example.c \
 *      devcheck/build/libkvazaar.a -lm -lpthread \
 *      -o "$TMPDIR/roi_rc_example"
 *
 * Run:
 *   "$TMPDIR/roi_rc_example" [width] [height] [frames] [hevc] [rec.yuv] [src.yuv]
 *
 * Note that roi_target_bits is a *planned* spatial budget, not a cap on the
 * number of bits the encoder actually writes: the real CABAC bit count feeds
 * the existing alpha/beta rate model training.
 ****************************************************************************/

#include "kvazaar.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DEFAULT_W 320
#define DEFAULT_H 240
#define DEFAULT_FRAMES 24
#define ROI_MAP_W 10
#define ROI_MAP_H 8

static void die(const char *msg)
{
  fprintf(stderr, "roi_rc_example: %s\n", msg);
  exit(1);
}

/* Fill one I420 frame with a deterministic synthetic sequence. */
static void make_source_frame(kvz_picture *pic, int w, int h, int n)
{
  /* Static-ish gradient background with a faint fixed texture. */
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      int v = 24 + (x * 48 / w) + (y * 30 / h) +
              (((x >> 4) ^ (y >> 4)) & 1) * 10;
      pic->y[y * pic->stride + x] = (kvz_pixel)(v < 0 ? 0 : (v > 255 ? 255 : v));
    }
  }

  /* Moving high-frequency block standing in for a face / text region.
   * It follows a rectangular path and carries a strong checker/stripe pattern
   * so the encoder has real detail to spend bits on. */
  const int bw = 64, bh = 64;
  int path_x[4] = { 24, w - bw - 24, w - bw - 24, 24 };
  int path_y[4] = { 24, 24, h - bh - 24, h - bh - 24 };
  int seg = n % (4 * 6);
  int corner = seg / 6;
  int step = seg % 6;
  int bx = path_x[corner] + (path_x[(corner + 1) % 4] - path_x[corner]) * step / 6;
  int by = path_y[corner] + (path_y[(corner + 1) % 4] - path_y[corner]) * step / 6;

  for (int dy = 0; dy < bh; ++dy) {
    int y = by + dy;
    if (y < 0 || y >= h) continue;
    for (int dx = 0; dx < bw; ++dx) {
      int x = bx + dx;
      if (x < 0 || x >= w) continue;
      int pattern = ((dx >> 2) ^ (dy >> 2) ^ (n & 1)) & 1;
      int stripe = (dx + dy + n * 3) & 7;
      int v = pattern ? 220 + stripe * 4 : 40 + stripe * 6;
      pic->y[y * pic->stride + x] = (kvz_pixel)(v > 255 ? 255 : v);
    }
  }

  /* Chroma: gentle frame-dependent variation, neutral otherwise. */
  for (int y = 0; y < h / 2; ++y) {
    for (int x = 0; x < w / 2; ++x) {
      pic->u[y * pic->stride / 2 + x] = (kvz_pixel)(128 + ((n & 1) ? 6 : -6));
      pic->v[y * pic->stride / 2 + x] = (kvz_pixel)128;
    }
  }

  /* Per-frame changing ROI map (arbitrary size, scaled onto the CTU grid by
   * the encoder with the same floor mapping as the legacy ROI input).
   * The moving face block covers one cell of the map; that cell gets a
   * strong negative offset (more budget / lower QP), the rest a mild positive
   * offset.  In roi-rc mode these offsets reshape the spatial bit budget via
   * r_i = 2^(-d_i/6) instead of being added to QP. */
  int8_t *roi = (int8_t *)calloc((size_t)ROI_MAP_W * ROI_MAP_H, sizeof(int8_t));
  if (!roi) die("calloc ROI map failed");
  for (int i = 0; i < ROI_MAP_W * ROI_MAP_H; ++i) roi[i] = 4;

  /* Map the face block's top-left into ROI cell coordinates and mark a
   * 2x2 cell region around it as the priority area. */
  int rx = bx * ROI_MAP_W / w;
  int ry = by * ROI_MAP_H / h;
  for (int y = ry; y < ry + 2 && y < ROI_MAP_H; ++y) {
    for (int x = rx; x < rx + 2 && x < ROI_MAP_W; ++x) {
      roi[x + y * ROI_MAP_W] = -12;
    }
  }

  pic->roi.width = ROI_MAP_W;
  pic->roi.height = ROI_MAP_H;
  pic->roi.roi_array = roi;
}

static void write_plane(FILE *f, const kvz_pixel *plane, int stride,
                        int width, int height)
{
  for (int y = 0; y < height; ++y) {
    if (fwrite(plane + (size_t)y * stride, sizeof(kvz_pixel), width, f) !=
        (size_t)width) {
      die("failed writing YUV plane");
    }
  }
}

int main(int argc, char **argv)
{
  const int w = argc > 1 ? atoi(argv[1]) : DEFAULT_W;
  const int h = argc > 2 ? atoi(argv[2]) : DEFAULT_H;
  const int nframes = argc > 3 ? atoi(argv[3]) : DEFAULT_FRAMES;
  const char *hevc_path = argc > 4 ? argv[4] : "roi_rc_example.hevc";
  const char *rec_path = argc > 5 ? argv[5] : "roi_rc_example_rec.yuv";
  const char *src_path = argc > 6 ? argv[6] : "roi_rc_example_src.yuv";

  if (w <= 0 || h <= 0 || (w % 2) || (h % 2) || nframes <= 0) {
    die("usage: roi_rc_example [width even] [height even] [frames] [hevc] [rec.yuv] [src.yuv]");
  }

  const kvz_api *api = kvz_api_get(8);
  if (!api) die("kvz_api_get(8) failed");

  kvz_config *cfg = api->config_alloc();
  if (!cfg || !api->config_init(cfg)) die("config alloc/init failed");

  char num[32];
  snprintf(num, sizeof(num), "%d", w);
  if (!api->config_parse(cfg, "width", num)) die("parse width failed");
  snprintf(num, sizeof(num), "%d", h);
  if (!api->config_parse(cfg, "height", num)) die("parse height failed");
  if (!api->config_parse(cfg, "preset", "ultrafast")) die("parse preset failed");
  if (!api->config_parse(cfg, "bitrate", "600000")) die("parse bitrate failed");
  if (!api->config_parse(cfg, "rc-algorithm", "lambda")) die("parse rc-algorithm failed");
  if (!api->config_parse(cfg, "roi-rc", "1")) die("parse roi-rc failed");
  /* Keep the example deterministic and simple to follow. */
  if (!api->config_parse(cfg, "threads", "1")) die("parse threads failed");
  if (!api->config_parse(cfg, "owf", "0")) die("parse owf failed");
  if (!api->config_parse(cfg, "wpp", "0")) die("parse wpp failed");
  if (!api->config_parse(cfg, "gop", "8")) die("parse gop failed");

  kvz_encoder *enc = api->encoder_open(cfg);
  if (!enc) {
    die("encoder_open failed (roi-rc requires bitrate>0 and rc-algorithm=lambda; "
        "see the error message above)");
  }

  FILE *hevc = fopen(hevc_path, "wb");
  FILE *rec = fopen(rec_path, "wb");
  FILE *src = fopen(src_path, "wb");
  if (!hevc || !rec || !src) die("failed to open output files");

  int frames_out = 0;
  for (int n = 0; n < nframes; ++n) {
    kvz_picture *pic = api->picture_alloc(w, h);
    if (!pic) die("picture_alloc failed");
    pic->pts = n;
    make_source_frame(pic, w, h, n);

    kvz_data_chunk *chunks = NULL;
    uint32_t len = 0;
    kvz_picture *rec_pic = NULL, *src_pic = NULL;
    kvz_frame_info info;
    memset(&info, 0, sizeof(info));

    if (!api->encoder_encode(enc, pic, &chunks, &len, &rec_pic, &src_pic, &info)) {
      die("encoder_encode failed");
    }
    for (kvz_data_chunk *c = chunks; c; c = c->next) {
      if (fwrite(c->data, 1, c->len, hevc) != c->len) die("write HEVC failed");
    }
    if (len > 0) {
      ++frames_out;
      if (rec_pic) {
        write_plane(rec, rec_pic->y, rec_pic->stride, rec_pic->width, rec_pic->height);
        write_plane(rec, rec_pic->u, rec_pic->stride_c, rec_pic->width_c, rec_pic->height_c);
        write_plane(rec, rec_pic->v, rec_pic->stride_c, rec_pic->width_c, rec_pic->height_c);
      }
      if (src_pic) {
        write_plane(src, src_pic->y, src_pic->stride, src_pic->width, src_pic->height);
        write_plane(src, src_pic->u, src_pic->stride_c, src_pic->width_c, src_pic->height_c);
        write_plane(src, src_pic->v, src_pic->stride_c, src_pic->width_c, src_pic->height_c);
      }
      printf("frame %2d: poc=%d qp=%d bytes=%u\n", n, info.poc, info.qp, len);
    }
    api->chunk_free(chunks);
    api->picture_free(rec_pic);
    api->picture_free(src_pic);
    api->picture_free(pic);
  }

  /* Flush the encoder pipeline. */
  for (int drain = 0; drain < nframes + 8; ++drain) {
    kvz_data_chunk *chunks = NULL;
    uint32_t len = 0;
    kvz_picture *rec_pic = NULL, *src_pic = NULL;
    kvz_frame_info info;
    memset(&info, 0, sizeof(info));
    if (!api->encoder_encode(enc, NULL, &chunks, &len, &rec_pic, &src_pic, &info)) {
      die("flush encoder_encode failed");
    }
    for (kvz_data_chunk *c = chunks; c; c = c->next) {
      if (fwrite(c->data, 1, c->len, hevc) != c->len) die("write HEVC failed");
    }
    if (len > 0) {
      ++frames_out;
      if (rec_pic) {
        write_plane(rec, rec_pic->y, rec_pic->stride, rec_pic->width, rec_pic->height);
        write_plane(rec, rec_pic->u, rec_pic->stride_c, rec_pic->width_c, rec_pic->height_c);
        write_plane(rec, rec_pic->v, rec_pic->stride_c, rec_pic->width_c, rec_pic->height_c);
      }
      if (src_pic) {
        write_plane(src, src_pic->y, src_pic->stride, src_pic->width, src_pic->height);
        write_plane(src, src_pic->u, src_pic->stride_c, src_pic->width_c, src_pic->height_c);
        write_plane(src, src_pic->v, src_pic->stride_c, src_pic->width_c, src_pic->height_c);
      }
      printf("flush %2d: poc=%d qp=%d bytes=%u\n", drain, info.poc, info.qp, len);
    }
    api->chunk_free(chunks);
    api->picture_free(rec_pic);
    api->picture_free(src_pic);
    if (len == 0 && drain > 2) break;
  }

  fclose(hevc);
  fclose(rec);
  fclose(src);
  api->encoder_close(enc);
  api->config_destroy(cfg);

  printf("roi_rc_example: encoded %d frames\n", frames_out);
  printf("  HEVC output      : %s\n", hevc_path);
  printf("  reconstructed YUV: %s (I420, %dx%d)\n", rec_path, w, h);
  printf("  source YUV       : %s (I420, %dx%d)\n", src_path, w, h);
  printf("Note: roi_target_bits is a planned budget, not a cap on actual bits.\n");
  return 0;
}

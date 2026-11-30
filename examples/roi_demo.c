/*
 * ROI demonstration.
 *
 * Usage: roi_demo <output-directory>
 *
 * Generates a 5-frame 128x128 raw I420 moving texture, an interleaved
 * 16x16 ROI map, then runs the real encoder and decoder from .task-build.
 * The original frames, the ROI map, the bitstream and both reconstructions
 * are written to the output directory and the dimensions, frame count and
 * encoder/decoder pixel equality are verified.
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#define WIDTH 128
#define HEIGHT 128
#define FRAMES 5
#define CELL 16

static int write_bytes(const char *path, const unsigned char *data, long n)
{
  FILE *f = fopen(path, "wb");
  if (!f) return -1;
  if (n && fwrite(data, 1, (size_t)n, f) != (size_t)n) { fclose(f); return -1; }
  fclose(f);
  return 0;
}

static long file_size(const char *path)
{
  FILE *f = fopen(path, "rb");
  long n;
  if (!f) return -1;
  if (fseek(f, 0, SEEK_END)) { fclose(f); return -1; }
  n = ftell(f);
  fclose(f);
  return n;
}

static unsigned char clamp255(int v)
{
  return (unsigned char)(v < 0 ? 0 : (v > 255 ? 255 : v));
}

/* Non-gray moving texture: a diagonal lattice with several amplitude and
 * chroma components, so the picture is far from a flat grey and P frames
 * carry real motion rather than skips. */
static int generate_input(const char *path)
{
  FILE *f = fopen(path, "wb");
  int fr, y, x, p;
  if (!f) return -1;
  for (fr = 0; fr < FRAMES; fr++) {
    for (y = 0; y < HEIGHT; y++) {
      for (x = 0; x < WIDTH; x++) {
        int sx = x + fr * 3;
        int sy = y + fr * 2;
        int v = 32 + (sx * 3 + sy * 5) % 96 + ((sx / 7 + sy / 5) % 2) * 64 +
                ((sx * 13 + sy * 7 + fr * 31) % 41) - 20;
        unsigned char c = clamp255(v);
        if (fwrite(&c, 1, 1, f) != 1) { fclose(f); return -1; }
      }
    }
    for (p = 0; p < 2; p++) {
      for (y = 0; y < HEIGHT / 2; y++) {
        for (x = 0; x < WIDTH / 2; x++) {
          int v = 64 + p * 64 + ((x * 5 + y * 3 + fr * 7) % 64) - 32;
          unsigned char c = clamp255(v);
          if (fwrite(&c, 1, 1, f) != 1) { fclose(f); return -1; }
        }
      }
    }
  }
  fclose(f);
  return 0;
}

/* Interleaved ROI map: four QP levels alternating per 16x16 cell, shifting
 * each frame so the map is not static. */
static int generate_roi(const char *path)
{
  FILE *f = fopen(path, "wb");
  int cx = WIDTH / CELL;
  int cy = HEIGHT / CELL;
  int fr, x, y;
  static const int levels[4] = {6, 18, 33, 48};
  if (!f) return -1;
  fprintf(f, "THOR_ROI_V1 %d %d %d\n", WIDTH, HEIGHT, FRAMES);
  for (fr = 0; fr < FRAMES; fr++) {
    for (y = 0; y < cy; y++) {
      for (x = 0; x < cx; x++) {
        int q = levels[(x + 2 * y + fr) & 3];
        fprintf(f, "%d%c", q, x + 1 == cx ? '\n' : ' ');
      }
    }
  }
  fclose(f);
  return 0;
}

int main(int argc, char **argv)
{
  char in[512], roi[512], bit[512], enc[512], dec[512];
  char cmd[2048];
  long want, got_enc, got_dec, i;
  unsigned char *a, *b;
  int eq = 1;

  if (argc != 2) {
    fprintf(stderr, "usage: %s <output-directory>\n", argv[0]);
    return 1;
  }
  snprintf(in, sizeof(in), "%s/input.yuv", argv[1]);
  snprintf(roi, sizeof(roi), "%s/roi.txt", argv[1]);
  snprintf(bit, sizeof(bit), "%s/stream.bit", argv[1]);
  snprintf(enc, sizeof(enc), "%s/encoder.yuv", argv[1]);
  snprintf(dec, sizeof(dec), "%s/decoded.yuv", argv[1]);

  if (generate_input(in) || generate_roi(roi)) {
    fprintf(stderr, "failed to generate demo input\n");
    return 1;
  }

  snprintf(cmd, sizeof(cmd),
           ".task-build/Thorenc -if %s -of %s -rf %s -width %d -height %d -n %d "
           "-qp 24 -encoder_speed 2 -cdef 0 -log2_sb_size 6 -roi %s "
           "> %s/encode.log 2>&1",
           in, bit, enc, WIDTH, HEIGHT, FRAMES, roi, argv[1]);
  if (system(cmd) != 0) {
    fprintf(stderr, "encoder failed\n");
    return 1;
  }
  snprintf(cmd, sizeof(cmd), ".task-build/Thordec %s %s > %s/decode.log 2>&1",
           bit, dec, argv[1]);
  if (system(cmd) != 0) {
    fprintf(stderr, "decoder failed\n");
    return 1;
  }

  want = (long)WIDTH * HEIGHT * 3 / 2 * FRAMES;
  got_enc = file_size(enc);
  got_dec = file_size(dec);
  if (got_enc != want || got_dec != want) {
    fprintf(stderr, "unexpected reconstruction sizes: %ld %ld want %ld\n",
            got_enc, got_dec, want);
    return 1;
  }

  {
    FILE *fa = fopen(enc, "rb");
    FILE *fb = fopen(dec, "rb");
    if (!fa || !fb) return 1;
    a = (unsigned char *)malloc(want);
    b = (unsigned char *)malloc(want);
    if (!a || !b || fread(a, 1, want, fa) != (size_t)want ||
        fread(b, 1, want, fb) != (size_t)want) {
      free(a); free(b); fclose(fa); fclose(fb);
      return 1;
    }
    fclose(fa);
    fclose(fb);
    for (i = 0; i < want; i++) if (a[i] != b[i]) { eq = 0; break; }
    free(a);
    free(b);
  }
  if (!eq) {
    fprintf(stderr, "encoder and decoder reconstructions differ\n");
    return 1;
  }

  if (file_size(bit) <= 0) {
    fprintf(stderr, "empty bitstream\n");
    return 1;
  }

  printf("ROI_DEMO frames=%d size=%dx%d yuv_bytes=%ld bitstream_bytes=%ld "
         "reconstruction_equal=1\n",
         FRAMES, WIDTH, HEIGHT, want, file_size(bit));
  return 0;
}

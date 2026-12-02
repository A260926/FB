/*
 * Generate the hand-authored source used to produce the production decode-path
 * bitstreams (subtest 7). Two identical frames are emitted so the encoder codes
 * the second as a zero-MV skip that reproduces the filtered first reference.
 *
 * usage: gen_stream_input width height nframes bitdepth out.yuv
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

int main(int argc, char **argv){
  if (argc != 6){ fprintf(stderr, "usage: %s w h n depth out\n", argv[0]); return 2; }
  int w = atoi(argv[1]), h = atoi(argv[2]), n = atoi(argv[3]), d = atoi(argv[4]);
  FILE *f = fopen(argv[5], "wb");
  if (!f){ perror("open"); return 3; }
  int maxv = (1 << d) - 1;

  for (int fr = 0; fr < n; fr++){
    for (int p = 0; p < 3; p++){
      int side = p ? w / 2 : w;
      int rows = p ? h / 2 : h;
      for (int y = 0; y < rows; y++){
        for (int x = 0; x < side; x++){
          /* deterministic, frame-independent pattern: every frame identical */
          int v = (17 * x + 29 * y + 100 + p * 911) & 255;
          if (x == side / 2) v = (v + 128) & 255;       /* sharp internal edge */
          v *= (1 << (d - 8));                          /* same shape both depths */
          if (x == 3 && y == 3) v = maxv;               /* extreme high */
          if (x == side - 4 && y == rows - 4) v = 0;    /* extreme low  */
          if (d == 8){
            fputc(v & 255, f);
          } else {
            uint16_t s = (uint16_t)v;
            fputc(s & 255, f);
            fputc((s >> 8) & 255, f);
          }
        }
      }
    }
  }
  if (fclose(f)){ perror("close"); return 4; }
  return 0;
}

// Feeds a WebP file to the incremental decoder in small pieces, the way a
// slow network delivers it, and compares against a one-shot decode.
//   stream_feed <file.webp> [piece_bytes]
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>

#include "webp/decode.h"

static double CpuSeconds(void) {
  struct rusage ru;
  getrusage(RUSAGE_SELF, &ru);
  return ru.ru_utime.tv_sec + ru.ru_utime.tv_usec * 1e-6 + ru.ru_stime.tv_sec +
         ru.ru_stime.tv_usec * 1e-6;
}

int main(int argc, char** argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: %s file.webp [piece_bytes]\n", argv[0]);
    return 2;
  }
  const long piece = (argc > 2) ? atol(argv[2]) : 128;
  FILE* f = fopen(argv[1], "rb");
  if (f == NULL || piece <= 0) return 2;
  fseek(f, 0, SEEK_END);
  const long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t* data = (uint8_t*)malloc(n);
  if (fread(data, 1, n, f) != (size_t)n) return 2;
  fclose(f);

  double t0 = CpuSeconds();
  int w = 0, h = 0;
  uint8_t* ref = WebPDecodeRGBA(data, n, &w, &h);
  const double one_shot = CpuSeconds() - t0;
  if (ref == NULL) {
    fprintf(stderr, "one-shot decode failed\n");
    return 1;
  }

  WebPIDecoder* idec = WebPINewRGB(MODE_RGBA, NULL, 0, 0);
  long off = 0, pieces = 0, first_rows_at = -1;
  VP8StatusCode st = VP8_STATUS_SUSPENDED;
  int last_y = 0, ow = 0, oh = 0, stride = 0;
  t0 = CpuSeconds();
  while (off < n && st == VP8_STATUS_SUSPENDED) {
    const long c = (n - off < piece) ? n - off : piece;
    st = WebPIAppend(idec, data + off, c);
    off += c;
    ++pieces;
    if (first_rows_at < 0 && WebPIDecGetRGB(idec, &last_y, &ow, &oh, &stride) &&
        last_y > 0) {
      first_rows_at = off;
    }
  }
  const double streamed = CpuSeconds() - t0;
  const uint8_t* out = WebPIDecGetRGB(idec, &last_y, &ow, &oh, &stride);
  int same = (st == VP8_STATUS_OK && out != NULL && ow == w && oh == h);
  for (int y = 0; same && y < h; ++y) {
    same = !memcmp(out + (size_t)y * stride, ref + (size_t)y * w * 4,
                   (size_t)w * 4);
  }
  printf("%s: %dx%d, %ld bytes\n", argv[1], w, h, n);
  printf("one-shot decode : %.3f s CPU\n", one_shot);
  printf("streamed decode : %.3f s CPU in %ld pieces of %ld bytes (%.1fx)\n",
         streamed, pieces, piece, one_shot > 0 ? streamed / one_shot : 0.0);
  printf("first rows shown after %ld bytes\n", first_rows_at);
  printf("pixels identical: %s\n", same ? "yes" : "NO");
  WebPIDelete(idec);
  WebPFree(ref);
  free(data);
  return same ? 0 : 1;
}

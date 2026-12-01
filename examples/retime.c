/*
** Retimed-source example.
**
** Usage: retime <output.pcm>
**
** Builds a synthetic two-channel source at 48 kHz, folds it through a piecewise
** map that contains at least one reversed (negative slope) segment and one
** parked (dwell) segment, renders 1024 output frames through the real cmixer
** core, and writes 4096 bytes of s16le interleaved PCM to the given path.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cmixer.h"

#define SOURCE_FRAMES   (256)
#define OUTPUT_FRAMES   (1024)

typedef struct {
  int pos;
} Gen;

static void generate(cm_Event *e) {
  Gen *g = e->udata;
  int i;

  switch (e->type) {
    case CM_EVENT_REWIND:
      g->pos = 0;
      break;

    case CM_EVENT_SAMPLES:
      for (i = 0; i < e->length / 2; i++) {
        int n = g->pos;
        /* Two different, clearly non-zero waveforms. */
        int left = (int) (12000. * (((n * 7) % 40) / 40.) - 6000.);
        int right = (int) (9000. * (((n * 11) % 31) / 31.) - 4500.);
        e->buffer[2 * i] = (cm_Int16) left;
        e->buffer[2 * i + 1] = (cm_Int16) right;
        g->pos++;
      }
      break;

    default:
      break;
  }
}

int main(int argc, char **argv) {
  Gen gen = {0};
  cm_SourceInfo info;
  cm_Source *src;
  cm_Int16 *out;
  FILE *fp;
  /* (0,0) -> (64,16): forward.  (64,16) -> (96,40): forward.
  ** (96,40) -> (150,10): reversed fold.
  ** (150,10) -> (200,10): parked (whole span lands in cell 10).
  ** (200,10) -> (256,1000): forward. */
  static const cm_RetimeKnot knots[] = {
    {0, 0}, {64, 16}, {96, 40}, {150, 10}, {200, 10}, {256, 1000}
  };
  int n;

  if (argc != 2) {
    fprintf(stderr, "usage: %s <output.pcm>\n", argv[0]);
    return 2;
  }

  cm_init(48000);
  info.handler = generate;
  info.udata = &gen;
  info.samplerate = 48000;
  info.length = SOURCE_FRAMES;

  src = cm_new_retimed_source(&info, knots,
      (int) (sizeof(knots) / sizeof(knots[0])), OUTPUT_FRAMES);
  if (!src) {
    fprintf(stderr, "cm_new_retimed_source failed: %s\n",
            cm_get_error() ? cm_get_error() : "(no error)");
    return 1;
  }

  out = calloc(OUTPUT_FRAMES * 2, sizeof(*out));
  if (!out) {
    fprintf(stderr, "out of memory\n");
    cm_destroy_source(src);
    return 1;
  }

  cm_play(src);
  cm_process(out, OUTPUT_FRAMES * 2);
  cm_destroy_source(src);

  /* Ensure the written frame really is non-silent. */
  for (n = 0; n < OUTPUT_FRAMES * 2; n++) {
    if (out[n] != 0) break;
  }
  if (n == OUTPUT_FRAMES * 2) {
    fprintf(stderr, "rendered output is silent\n");
    free(out);
    return 1;
  }

  fp = fopen(argv[1], "wb");
  if (!fp) {
    fprintf(stderr, "could not open %s\n", argv[1]);
    free(out);
    return 1;
  }
  if (fwrite(out, sizeof(*out), OUTPUT_FRAMES * 2, fp) !=
      (size_t) OUTPUT_FRAMES * 2) {
    fprintf(stderr, "could not write %s\n", argv[1]);
    fclose(fp);
    free(out);
    return 1;
  }
  fclose(fp);
  free(out);
  return 0;
}

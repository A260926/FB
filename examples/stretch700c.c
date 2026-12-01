/*---------------------------------------------------------------------------*\

  FILE........: stretch700c.c
  AUTHOR......: Codec2 contributors
  DATE CREATED: 2026

  Example of pitch-preserving half-speed playback of a Codec 2 700C stream
  using the streaming parameter-domain stretcher.

  The program makes a short synthetic utterance, encodes it into 700C
  packets, plays those packets back at half speed (step = 32768), and writes
  the resulting 8 kHz 16-bit PCM to .task-build/stretch700c.pcm.

  Parameter clock: the stretcher's source coordinate x is measured in Q16
  units of 10 ms, so one 700C interval is 4*65536.  After each real 80 sample
  output sub-frame x advances by the current step; half speed therefore uses
  step 32768.  Note that half speed produces twice as many output sub-frames
  as the source has intervals, while the pitch stays tied to the source Wo.

  End of stream: call codec2_700c_stretch_finish() once every packet has been
  pushed.  The stretcher then renders the remaining source up to
  x < 4*N*65536 and keeps returning -2 afterwards; it does not add a tail.

\*---------------------------------------------------------------------------*/

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "codec2.h"

#define FRAME_SAMPLES 320
#define SUBFRAME 80
#define N_FRAMES 40

static double synth_sample(int n) {
  /* A crude voiced "ahh" with a little formant shaping, plus a short burst
     of unvoiced noise at the start so the voicing switch is exercised. */
  double t = (double)n / 8000.0;
  double f0 = 110.0 + 25.0 * sin(2.0 * M_PI * 1.3 * t);
  double phase = 2.0 * M_PI * f0 * t;
  double v = 0.0;
  int h;
  for (h = 1; h <= 8; ++h) v += sin(h * phase) / h;
  if (n < 800) v += 0.4 * sin(2.0 * M_PI * 1733.0 * t);
  v *= 2500.0;
  if (v > 32000.0) v = 32000.0;
  if (v < -32000.0) v = -32000.0;
  return v;
}

int main(void) {
  struct CODEC2 *enc = codec2_create(CODEC2_MODE_700C);
  struct CODEC2_700C_STRETCH *stretch = codec2_700c_stretch_create(0x12345678u);
  unsigned char packets[N_FRAMES][4];
  short frame[FRAME_SAMPLES];
  short pcm[SUBFRAME];
  FILE *f;
  int n, p, written = 0;

  if (enc == NULL || stretch == NULL) {
    fprintf(stderr, "failed to create codec state\n");
    return 1;
  }

  /* Generate and encode the source. */
  for (n = 0; n < N_FRAMES; ++n) {
    int i;
    for (i = 0; i < FRAME_SAMPLES; ++i)
      frame[i] = (short)synth_sample(n * FRAME_SAMPLES + i);
    codec2_encode(enc, packets[n], frame);
  }
  codec2_destroy(enc);

  f = fopen(".task-build/stretch700c.pcm", "wb");
  if (f == NULL) {
    fprintf(stderr, "cannot open .task-build/stretch700c.pcm (run from the "
                    "repository root)\n");
    codec2_700c_stretch_destroy(stretch);
    return 1;
  }

  /* Half speed: 0.5x of the source parameter clock. */
  if (codec2_700c_stretch_set_step(stretch, 32768) != 0) return 1;

  p = 0;
  for (;;) {
    int r;
    /* Keep the queue fed, respecting the "queue full, retry later" result. */
    while (p < N_FRAMES && codec2_700c_stretch_push(stretch, packets[p], 4) == 0)
      ++p;
    if (p == N_FRAMES) codec2_700c_stretch_finish(stretch);

    r = codec2_700c_stretch_render(stretch, pcm, SUBFRAME);
    if (r == SUBFRAME) {
      fwrite(pcm, sizeof(pcm[0]), SUBFRAME, f);
      written += SUBFRAME;
      continue;
    }
    if (r == 0) continue; /* waiting for the next right end point */
    if (r == -2) break;   /* finished stream fully played */
    fprintf(stderr, "render error %d\n", r);
    fclose(f);
    codec2_700c_stretch_destroy(stretch);
    return 1;
  }

  fclose(f);
  codec2_700c_stretch_destroy(stretch);

  if (written == 0) {
    fprintf(stderr, "no PCM produced\n");
    return 1;
  }
  printf("wrote %d samples (%d sub-frames) at half speed to "
         ".task-build/stretch700c.pcm\n",
         written, written / SUBFRAME);
  return 0;
}

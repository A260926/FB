/* Background-noise level check for the speexdsp preprocessor.
 *
 * Feeds stationary white noise at the requested levels (dBFS) through
 * speex_preprocess_run() with denoising enabled and prints how much the
 * residual noise is attenuated relative to the input, measured over the
 * second half of each run.
 *
 * usage: levelcheck [-s seconds] [level_dBFS ...]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#include "speex/speex_preprocess.h"

#define FRAME 160
#define RATE  8000

static uint64_t rng_state;

static double urand(void)
{
   rng_state ^= rng_state << 13;
   rng_state ^= rng_state >> 7;
   rng_state ^= rng_state << 17;
   return ((rng_state >> 11) + 0.5) / 9007199254740992.0;
}

static double gauss(void)
{
   return sqrt(-2 * log(urand())) * cos(2 * M_PI * urand());
}

static double run_level(double level_db, double seconds)
{
   SpeexPreprocessState *st;
   int on = 1;
   long nframes = (long)(seconds * RATE / FRAME);
   long f;
   double sigma = 32768.0 * pow(10.0, level_db / 20.0);
   double in_e = 0, out_e = 0;
   spx_int16_t x[FRAME];

   rng_state = 0x9E3779B97F4A7C15ULL;
   st = speex_preprocess_state_init(FRAME, RATE);
   speex_preprocess_ctl(st, SPEEX_PREPROCESS_SET_DENOISE, &on);
   for (f = 0; f < nframes; f++)
   {
      int i;
      double fin = 0;
      for (i = 0; i < FRAME; i++)
      {
         double v = sigma * gauss();
         if (v > 32767) v = 32767;
         if (v < -32768) v = -32768;
         x[i] = (spx_int16_t)lrint(v);
         fin += (double)x[i] * x[i];
      }
      speex_preprocess_run(st, x);
      if (f >= nframes / 2)
      {
         in_e += fin;
         for (i = 0; i < FRAME; i++)
            out_e += (double)x[i] * x[i];
      }
   }
   speex_preprocess_state_destroy(st);
   if (in_e <= 0)
      return 0;
   if (out_e <= 0)
      return -INFINITY;
   return 10 * log10(out_e / in_e);
}

int main(int argc, char **argv)
{
   double seconds = 60;
   double levels[64];
   int nlev = 0, i;

   for (i = 1; i < argc && nlev < 64; i++)
   {
      if (!strcmp(argv[i], "-s") && i + 1 < argc)
         seconds = atof(argv[++i]);
      else
         levels[nlev++] = atof(argv[i]);
   }
   if (nlev == 0)
   {
      levels[nlev++] = -30;
      levels[nlev++] = -60;
   }
#ifdef FIXED_POINT
   printf("build: fixed-point\n");
#else
   printf("build: floating-point\n");
#endif
   printf("input_dBFS  residual_noise_dB\n");
   for (i = 0; i < nlev; i++)
      printf("%10.1f  %17.2f\n", levels[i], run_level(levels[i], seconds));
   return 0;
}

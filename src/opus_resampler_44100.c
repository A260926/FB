/* Copyright (c) 2026 Xiph.Org Foundation
   Redistribution and use in source and binary forms, with or without
   modification, are permitted provided that the following conditions
   are met:

   - Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.

   - Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
   ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
   LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
   A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER
   OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
   EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
   PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
   PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
   LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
   NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
   SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "opus_resampler_44100.h"

#include <math.h>
#include <string.h>

#if OPUS_R44100_AVAILABLE

#define R44100_PI 3.14159265358979323846

/* The 147 filter phases, generated once and shared by every decoder. */
static float r44100_coeffs[OPUS_R44100_PHASES][OPUS_R44100_TAPS];
static int r44100_coeffs_ready;

static double r44100_sinc(double z)
{
   if (z == 0.0)
      return 1.0;
   return sin(R44100_PI*z)/(R44100_PI*z);
}

static void r44100_init_coeffs(void)
{
   /* c = 0.45*147/160 */
   const double c = 0.45*(double)OPUS_R44100_DEN/(double)OPUS_R44100_NUM;
   int f, k;
   if (r44100_coeffs_ready)
      return;
   for (f=0;f<OPUS_R44100_PHASES;f++)
   {
      double a[OPUS_R44100_TAPS];
      double norm = 0.0;
      for (k=0;k<OPUS_R44100_TAPS;k++)
      {
         double z = 2.0*c*((double)k + (double)f/OPUS_R44100_PHASES
               - (OPUS_R44100_TAPS-1)/2.0);
         double w = 0.42
               - 0.5*cos(2.0*R44100_PI*k/(OPUS_R44100_TAPS-1))
               + 0.08*cos(4.0*R44100_PI*k/(OPUS_R44100_TAPS-1));
         a[k] = 2.0*c*r44100_sinc(z)*w;
         norm += a[k];
      }
      for (k=0;k<OPUS_R44100_TAPS;k++)
         r44100_coeffs[f][k] = (float)(a[k]/norm);
   }
   r44100_coeffs_ready = 1;
}

int opus_r44100_total_frames(opus_int64 src_frames)
{
   return (int)(src_frames*OPUS_R44100_DEN/OPUS_R44100_NUM);
}

int opus_r44100_frames_for(const OpusResampler44100 *st, int src_frames)
{
   opus_int64 end_count = st->src_count + src_frames;
   return opus_r44100_total_frames(end_count)
         - opus_r44100_total_frames(st->src_count);
}

void opus_r44100_init(OpusResampler44100 *st, int channels)
{
   r44100_init_coeffs();
   memset(st, 0, sizeof(*st));
   st->channels = channels;
}

void opus_r44100_reset(OpusResampler44100 *st)
{
   int channels = st->channels;
   memset(st, 0, sizeof(*st));
   st->channels = channels;
}

/* Reads source frame q for channel ch, taking the current block (frames
   [src_count, src_count+src_len)) or the retained ring history, with frames
   before time zero reading as zero. */
static float r44100_fetch(const OpusResampler44100 *st, const float *src,
      int src_len, int ch, opus_int64 q)
{
   if (q < 0)
      return 0.0f;
   if (q >= st->src_count)
      return src[(int)(q-st->src_count)*st->channels+ch];
   (void)src_len;
   return st->history[ch][(int)(q & (OPUS_R44100_TAPS-1))];
}

int opus_r44100_process(OpusResampler44100 *st, const float *src, int src_len,
      float *out, int out_capacity)
{
   opus_int64 end_src;
   opus_int64 m;
   int produced;
   int ch;
   int i;

   if (src_len <= 0)
      return 0;
   r44100_init_coeffs();
   end_src = st->src_count + src_len;
   produced = opus_r44100_total_frames(end_src)
         - opus_r44100_total_frames(st->src_count);
   /* Reject before touching anything so a too-small output buffer leaves the
      codec clock, FIR history and caller's buffer completely untouched. */
   if (produced > out_capacity)
      return OPUS_BUFFER_TOO_SMALL;

   m = st->out_count;
   for (i=0;i<produced;i++)
   {
      /* t = m*160/147; n = floor(t); f = t-n evaluated in exact integers. */
      opus_int64 n = m*OPUS_R44100_NUM/OPUS_R44100_DEN;
      int f = (int)(m*OPUS_R44100_NUM - n*OPUS_R44100_DEN);
      for (ch=0;ch<st->channels;ch++)
      {
         const float *h = r44100_coeffs[f];
         double acc = 0.0;
         int k;
         for (k=0;k<OPUS_R44100_TAPS;k++)
            acc += (double)h[k]*r44100_fetch(st, src, src_len, ch, n-k);
         out[i*st->channels+ch] = (float)acc;
      }
      m++;
   }

   /* Retain exactly the last 64 source frames per channel. */
   for (ch=0;ch<st->channels;ch++)
   {
      for (i=0;i<src_len;i++)
      {
         opus_int64 q = st->src_count+i;
         st->history[ch][(int)(q & (OPUS_R44100_TAPS-1))] =
               src[i*st->channels+ch];
      }
   }
   st->src_count = end_src;
   st->out_count = m;
   return produced;
}

#endif /* OPUS_R44100_AVAILABLE */

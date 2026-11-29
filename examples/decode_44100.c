/* decode_44100.c -- demonstration of the 44.1 kHz float decoder mode.

   The program encodes a continuous stream of 2.5 ms (120 source frame)
   packets with a normal 48 kHz encoder, decodes them once with an ordinary
   48 kHz decoder and once through the new 44.1 kHz entry point, and checks
   the 44.1 kHz PCM against an independent, scalar implementation of the
   reference FIR conversion. No audio devices, files or downloads are used.

   Capacity and latency of the new mode:
     * After S successfully delivered 48 kHz source frames, the decoder has
       produced exactly floor(S*147/160) output frames in total. A 2.5 ms
       packet (120 source frames) therefore yields 110 or 111 output frames,
       and the largest legal 120 ms packet (5760 source frames) yields at
       most 5292 output frames per channel; the output buffer passed to
       opus_decode_float() must hold that many frames or the call returns
       OPUS_BUFFER_TOO_SMALL without consuming the packet.
     * PLC and FEC requests use frame_size = 441*k (10*k ms), k = 1..12.
     * The causal FIR keeps only 64 source frames (1.333 ms at 48 kHz) of
       bounded history per channel and has a group delay around 31.5 source
       frames (~0.66 ms). No PCM is buffered beyond the current packet and
       no tail frames are appended. */

#include "opus.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define TAPS 64
#define PHASES 147
#define CHANNELS 2
#define PACKET_SRC_FRAMES 120
#define N_PACKETS 40
#define MAX_OUT 5300

static double fir[PHASES][TAPS];

static void fir_init(void)
{
   const double c = 0.45*147.0/160.0;
   int f, k;
   for (f=0;f<PHASES;f++)
   {
      double a[TAPS], norm = 0.0;
      for (k=0;k<TAPS;k++)
      {
         double z = 2.0*c*((double)k + (double)f/PHASES - 31.5);
         double sc = (z == 0.0) ? 1.0 : sin(M_PI*z)/(M_PI*z);
         double w = 0.42 - 0.5*cos(2.0*M_PI*k/63.0)
               + 0.08*cos(4.0*M_PI*k/63.0);
         a[k] = 2.0*c*sc*w;
         norm += a[k];
      }
      for (k=0;k<TAPS;k++)
         fir[f][k] = a[k]/norm;
   }
}

/* Scalar reference conversion with only the 64-frame per-channel history. */
typedef struct {
   long long src_count;
   long long out_count;
   float history[CHANNELS][TAPS];
} RefState;

static float ref_fetch(const RefState *r, const float *block, int ch,
      long long q)
{
   if (q < 0)
      return 0.0f;
   if (q >= r->src_count)
      return block[(int)(q-r->src_count)*CHANNELS+ch];
   return r->history[ch][(int)(q & (TAPS-1))];
}

static int ref_process(RefState *r, const float *src, int src_len,
      float *out)
{
   long long end = r->src_count + src_len;
   int produced = (int)(end*147/160 - r->src_count*147/160);
   long long m = r->out_count;
   int i, ch, k;
   for (i=0;i<produced;i++)
   {
      long long n = m*160/147;
      int f = (int)(m*160 - n*147);
      for (ch=0;ch<CHANNELS;ch++)
      {
         double acc = 0.0;
         for (k=0;k<TAPS;k++)
            acc += fir[f][k]*ref_fetch(r, src, ch, n-k);
         out[i*CHANNELS+ch] = (float)acc;
      }
      m++;
   }
   for (ch=0;ch<CHANNELS;ch++)
      for (i=0;i<src_len;i++)
         r->history[ch][(int)((r->src_count+i) & (TAPS-1))] =
               src[i*CHANNELS+ch];
   r->src_count = end;
   r->out_count = m;
   return produced;
}

int main(void)
{
   int err, p;
   OpusEncoder *enc;
   OpusDecoder *dec48, *dec44;
   RefState ref;
   unsigned char packet[4000];
   static float input[PACKET_SRC_FRAMES*CHANNELS];
   static float pcm48[PACKET_SRC_FRAMES*CHANNELS];
   static float pcm44[MAX_OUT*CHANNELS];
   static float pcm_ref[MAX_OUT*CHANNELS];
   long long total_src = 0;
   long long total_out = 0;
   double energy = 0.0;
   double worst = 0.0;

   fir_init();
   enc = opus_encoder_create(48000, CHANNELS,
         OPUS_APPLICATION_RESTRICTED_LOWDELAY, &err);
   if (enc == NULL || err != OPUS_OK)
   {
      puts("OPUS_44100_DEMO_FAIL encoder");
      return 1;
   }
   dec48 = opus_decoder_create(48000, CHANNELS, &err);
   dec44 = opus_decoder_create(44100, CHANNELS, &err);
   if (dec48 == NULL || dec44 == NULL || err != OPUS_OK)
   {
      puts("OPUS_44100_DEMO_FAIL decoder");
      return 1;
   }
   {
      opus_int32 rate = 0;
      if (opus_decoder_ctl(dec44, OPUS_GET_SAMPLE_RATE(&rate)) != OPUS_OK
            || rate != 44100)
      {
         puts("OPUS_44100_DEMO_FAIL rate");
         return 1;
      }
   }
   memset(&ref, 0, sizeof(ref));

   for (p=0;p<N_PACKETS;p++)
   {
      int bytes, n48, n44, nref, expected;
      int i;
      for (i=0;i<PACKET_SRC_FRAMES*CHANNELS;i++)
      {
         long long g = (long long)p*PACKET_SRC_FRAMES*CHANNELS + i;
         input[i] = (float)(0.3*sin(g*0.071)
               + 0.17*cos(g*0.029 + 1.3)
               + 0.08*sin(g*0.173));
      }
      bytes = opus_encode_float(enc, input, PACKET_SRC_FRAMES, packet,
            sizeof(packet));
      if (bytes <= 0)
      {
         puts("OPUS_44100_DEMO_FAIL encode");
         return 1;
      }
      n48 = opus_decode_float(dec48, packet, bytes, pcm48,
            PACKET_SRC_FRAMES, 0);
      if (n48 != PACKET_SRC_FRAMES)
      {
         puts("OPUS_44100_DEMO_FAIL decode48");
         return 1;
      }
      nref = ref_process(&ref, pcm48, n48, pcm_ref);
      expected = (int)(((total_src+n48)*147/160)
            - (total_src*147/160));
      if (nref != expected)
      {
         puts("OPUS_44100_DEMO_FAIL reference count");
         return 1;
      }
      /* A buffer one frame short must be rejected. */
      if (opus_decode_float(dec44, packet, bytes, pcm44, nref-1, 0)
            != OPUS_BUFFER_TOO_SMALL)
      {
         puts("OPUS_44100_DEMO_FAIL capacity");
         return 1;
      }
      n44 = opus_decode_float(dec44, packet, bytes, pcm44, MAX_OUT, 0);
      if (n44 != nref)
      {
         puts("OPUS_44100_DEMO_FAIL decode44 count");
         return 1;
      }
      for (i=0;i<n44*CHANNELS;i++)
      {
         double d = fabs((double)pcm44[i] - pcm_ref[i]);
         if (d > worst)
            worst = d;
         if (!isfinite(pcm44[i]))
         {
            puts("OPUS_44100_DEMO_FAIL nonfinite");
            return 1;
         }
         energy += (double)pcm44[i]*pcm44[i];
      }
      total_src += n48;
      total_out += n44;
   }

   if (worst > 3e-6 || energy <= 0.0)
   {
      puts("OPUS_44100_DEMO_FAIL pcm");
      return 1;
   }
   if (total_out != total_src*147/160)
   {
      puts("OPUS_44100_DEMO_FAIL cumulative");
      return 1;
   }

   printf("encoded %d x 2.5 ms packets; %lld 48 kHz source frames -> "
         "%lld 44.1 kHz output frames\n",
         N_PACKETS, total_src, total_out);
   printf("max abs error vs scalar reference FIR: %.3g; output energy: "
         "%.6f\n", worst, energy);
   puts("capacity: provide floor(S*147/160) output frames (up to 5292 per "
         "channel for a 120 ms packet); PLC/FEC use frame_size=441*k");
   puts("latency: 64-frame (1.333 ms) bounded FIR history, ~0.66 ms group "
         "delay, no tail frames, no heap allocation while decoding");
   puts("OPUS_44100_DEMO_OK");

   opus_decoder_destroy(dec44);
   opus_decoder_destroy(dec48);
   opus_encoder_destroy(enc);
   return 0;
}

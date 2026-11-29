/* Contract tests for the 44.1 kHz float decoder mode.
   Registered through task_support/check.h; the task driver supplies main(). */

#include "../../task_support/check.h"
#include "opus.h"
#include "opus_multistream.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define TAPS 64
#define PHASES 147
#define MAX_CH 6
#define MAX_SRC 5760
#define MAX_OUT 5300

static double fir_coeffs[PHASES][TAPS];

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
         fir_coeffs[f][k] = a[k]/norm;
   }
}

/* Independent scalar implementation of the reference conversion, keeping
   only the bounded 64-frame per-channel history. */
typedef struct {
   long long src_count;
   long long out_count;
   int channels;
   float history[MAX_CH][TAPS];
} RefState;

static void ref_reset(RefState *r, int channels)
{
   memset(r, 0, sizeof(*r));
   r->channels = channels;
}

static float ref_fetch(const RefState *r, const float *block, int len,
      int ch, long long q)
{
   (void)len;
   if (q < 0)
      return 0.0f;
   if (q >= r->src_count)
      return block[(int)(q-r->src_count)*r->channels+ch];
   return r->history[ch][(int)(q & (TAPS-1))];
}

static int ref_process(RefState *r, const float *src, int src_len,
      float *out, int out_capacity)
{
   long long end = r->src_count + src_len;
   int produced = (int)(end*147/160 - r->src_count*147/160);
   long long m;
   int i, ch, k;
   if (produced > out_capacity)
      return -1;
   m = r->out_count;
   for (i=0;i<produced;i++)
   {
      long long n = m*160/147;
      int f = (int)(m*160 - n*147);
      for (ch=0;ch<r->channels;ch++)
      {
         double acc = 0.0;
         for (k=0;k<TAPS;k++)
            acc += fir_coeffs[f][k]*ref_fetch(r, src, src_len, ch, n-k);
         out[i*r->channels+ch] = (float)acc;
      }
      m++;
   }
   for (ch=0;ch<r->channels;ch++)
      for (i=0;i<src_len;i++)
         r->history[ch][(int)((r->src_count+i) & (TAPS-1))] =
               src[i*r->channels+ch];
   r->src_count = end;
   r->out_count = m;
   return produced;
}

static float test_tone(int ch, long long g)
{
   /* Asymmetric, nonzero, channel-distinct material. */
   return (float)(0.31*sin(g*0.037 + ch*1.7)
         + 0.17*cos(g*0.083 + ch*0.9)
         + 0.09*sin(g*0.191 + ch*0.4));
}

static void fill_tone(float *buf, int frames, int channels, long long base)
{
   int i, ch;
   for (i=0;i<frames;i++)
      for (ch=0;ch<channels;ch++)
         buf[i*channels+ch] = test_tone(ch, (base+i)*channels+ch);
}

static double max_abs_diff(const float *a, const float *b, int n)
{
   double m = 0.0;
   int i;
   for (i=0;i<n;i++)
   {
      double d = fabs((double)a[i] - b[i]);
      if (d > m)
         m = d;
   }
   return m;
}

/* ---- clock group ----------------------------------------------------- */

static int clock_mixed_packets(void)
{
   enum { C = 2 };
   int err, i;
   OpusEncoder *en;
   OpusDecoder *d48, *d44;
   RefState ref;
   unsigned char pkt[4000];
   static float in[MAX_SRC*C], p48[MAX_SRC*C], p44[MAX_OUT*C], pref[MAX_OUT*C];
   const int sizes[] = {120, 240, 960, 120, 120, 240, 960, 240, 120};
   long long base = 0;
   opus_int32 rate = 0, duration = 0;

   fir_init();
   en = opus_encoder_create(48000, C, OPUS_APPLICATION_RESTRICTED_LOWDELAY, &err);
   TASK_CHECK(en != NULL && err == OPUS_OK);
   d48 = opus_decoder_create(48000, C, &err);
   TASK_CHECK(d48 != NULL);
   d44 = opus_decoder_create(44100, C, &err);
   TASK_CHECK(d44 != NULL);
   TASK_CHECK(opus_decoder_ctl(d44, OPUS_GET_SAMPLE_RATE(&rate)) == OPUS_OK);
   TASK_CHECK(rate == 44100);
   ref_reset(&ref, C);

   for (i=0;i<(int)(sizeof(sizes)/sizeof(sizes[0]));i++)
   {
      int L = sizes[i];
      int nb, n48, want, pred, pred_again, n44;
      fill_tone(in, L, C, base);
      nb = opus_encode_float(en, in, L, pkt, sizeof(pkt));
      TASK_CHECK(nb > 0);
      n48 = opus_decode_float(d48, pkt, nb, p48, MAX_SRC, 0);
      TASK_CHECK(n48 == L);
      want = ref_process(&ref, p48, n48, pref, MAX_OUT);
      TASK_CHECK(want > 0);

      /* Repeated prediction queries must not move the clock. */
      pred = opus_decoder_get_nb_samples(d44, pkt, nb);
      pred_again = opus_decoder_get_nb_samples(d44, pkt, nb);
      TASK_CHECK(pred == want && pred_again == want);

      /* Stateless helper keeps its original, rate-based meaning. */
      TASK_CHECK(opus_packet_get_nb_samples(pkt, nb, 44100)
            == opus_packet_get_nb_frames(pkt, nb)
               *opus_packet_get_samples_per_frame(pkt, 44100));

      n44 = opus_decode_float(d44, pkt, nb, p44, MAX_OUT, 0);
      TASK_CHECK(n44 == want);
      TASK_CHECK(max_abs_diff(p44, pref, n44*C) <= 3e-6);
      TASK_CHECK(opus_decoder_ctl(d44,
            OPUS_GET_LAST_PACKET_DURATION(&duration)) == OPUS_OK);
      TASK_CHECK(duration == want);
      base += L;
   }
   TASK_CHECK(ref.src_count == base);
   TASK_CHECK(ref.out_count == (long long)(base*147/160));

   opus_decoder_destroy(d44);
   opus_decoder_destroy(d48);
   opus_encoder_destroy(en);
   return 0;
}

static int clock_long_prefix(void)
{
   enum { C = 1, PACKETS = 48 };
   int err, p;
   OpusEncoder *en;
   OpusDecoder *d48, *d44;
   RefState ref;
   unsigned char pkt[4000];
   static float in[120], p48[120], p44[200], pref[200];
   long long base = 0;

   fir_init();
   en = opus_encoder_create(48000, C, OPUS_APPLICATION_RESTRICTED_LOWDELAY, &err);
   TASK_CHECK(en != NULL);
   d48 = opus_decoder_create(48000, C, &err);
   TASK_CHECK(d48 != NULL);
   d44 = opus_decoder_create(44100, C, &err);
   TASK_CHECK(d44 != NULL);
   ref_reset(&ref, C);

   /* A long 2.5 ms prefix cycles the 64-frame history many times before the
      mixed-size tail, so ring wrap and the packet-boundary clock are tested. */
   for (p=0;p<PACKETS;p++)
   {
      int L = 120;
      int nb, n48, want, n44;
      fill_tone(in, L, C, base);
      nb = opus_encode_float(en, in, L, pkt, sizeof(pkt));
      TASK_CHECK(nb > 0);
      n48 = opus_decode_float(d48, pkt, nb, p48, MAX_SRC, 0);
      TASK_CHECK(n48 == L);
      want = ref_process(&ref, p48, n48, pref, 200);
      TASK_CHECK(want > 0);
      n44 = opus_decode_float(d44, pkt, nb, p44, 200, 0);
      TASK_CHECK(n44 == want);
      TASK_CHECK(max_abs_diff(p44, pref, n44) <= 3e-6);
      base += L;
   }
   /* Tail of 5 ms and 20 ms packets. */
   for (p=0;p<6;p++)
   {
      int L = (p & 1) ? 240 : 960;
      static float tin[MAX_SRC], t48[MAX_SRC], t44[MAX_OUT], tref[MAX_OUT];
      int nb, n48, want, n44;
      fill_tone(tin, L, C, base);
      nb = opus_encode_float(en, tin, L, pkt, sizeof(pkt));
      TASK_CHECK(nb > 0);
      n48 = opus_decode_float(d48, pkt, nb, t48, MAX_SRC, 0);
      TASK_CHECK(n48 == L);
      want = ref_process(&ref, t48, n48, tref, MAX_OUT);
      n44 = opus_decode_float(d44, pkt, nb, t44, MAX_OUT, 0);
      TASK_CHECK(n44 == want);
      TASK_CHECK(max_abs_diff(t44, tref, n44) <= 3e-6);
      base += L;
   }
   TASK_CHECK(ref.out_count == (long long)(base*147/160));

   opus_decoder_destroy(d44);
   opus_decoder_destroy(d48);
   opus_encoder_destroy(en);
   return 0;
}

static int clock_capacity_retry(void)
{
   enum { C = 2 };
   int err, p;
   OpusEncoder *en;
   OpusDecoder *d48, *d44, *dclean;
   RefState ref;
   unsigned char pkt[4000];
   static float in[240*C], p48[240*C], p44[MAX_OUT*C], pref[MAX_OUT*C];
   static float clean_out[MAX_OUT*C];
   long long base = 0;

   fir_init();
   en = opus_encoder_create(48000, C, OPUS_APPLICATION_RESTRICTED_LOWDELAY, &err);
   TASK_CHECK(en != NULL);
   d48 = opus_decoder_create(48000, C, &err);
   TASK_CHECK(d48 != NULL);
   d44 = opus_decoder_create(44100, C, &err);
   TASK_CHECK(d44 != NULL);
   dclean = opus_decoder_create(44100, C, &err);
   TASK_CHECK(dclean != NULL);
   ref_reset(&ref, C);

   for (p=0;p<10;p++)
   {
      int L = 240;
      int nb, n48, want, rc, n44, nclean;
      fill_tone(in, L, C, base);
      nb = opus_encode_float(en, in, L, pkt, sizeof(pkt));
      TASK_CHECK(nb > 0);
      n48 = opus_decode_float(d48, pkt, nb, p48, MAX_SRC, 0);
      TASK_CHECK(n48 == L);
      want = ref_process(&ref, p48, n48, pref, MAX_OUT);

      /* One frame of capacity short: reject and preserve every state. */
      rc = opus_decode_float(d44, pkt, nb, p44, want-1, 0);
      TASK_CHECK(rc == OPUS_BUFFER_TOO_SMALL);

      n44 = opus_decode_float(d44, pkt, nb, p44, MAX_OUT, 0);
      TASK_CHECK(n44 == want);
      TASK_CHECK(max_abs_diff(p44, pref, n44*C) <= 3e-6);

      /* A decoder that never saw the failed call must produce identical PCM. */
      nclean = opus_decode_float(dclean, pkt, nb, clean_out, MAX_OUT, 0);
      TASK_CHECK(nclean == n44);
      TASK_CHECK(max_abs_diff(p44, clean_out, n44*C) == 0.0);
      base += L;
   }

   opus_decoder_destroy(dclean);
   opus_decoder_destroy(d44);
   opus_decoder_destroy(d48);
   opus_encoder_destroy(en);
   return 0;
}

static int clock_clone_reset(void)
{
   enum { C = 2 };
   int err, p, size;
   OpusEncoder *en;
   OpusDecoder *d44, *clone, *fresh;
   unsigned char pkt[4000];
   static float in[240*C], a[MAX_OUT*C], b[MAX_OUT*C], c[MAX_OUT*C];
   long long base = 0;

   fir_init();
   en = opus_encoder_create(48000, C, OPUS_APPLICATION_RESTRICTED_LOWDELAY, &err);
   TASK_CHECK(en != NULL);
   d44 = opus_decoder_create(44100, C, &err);
   TASK_CHECK(d44 != NULL);

   for (p=0;p<6;p++)
   {
      int nb;
      fill_tone(in, 240, C, base);
      nb = opus_encode_float(en, in, 240, pkt, sizeof(pkt));
      TASK_CHECK(nb > 0);
      TASK_CHECK(opus_decode_float(d44, pkt, nb, a, MAX_OUT, 0) > 0);
      base += 240;
   }

   /* Copying the decoder memory must yield an independently playable clone. */
   size = opus_decoder_get_size(C);
   TASK_CHECK(size > 0);
   clone = (OpusDecoder*)malloc((size_t)size);
   TASK_CHECK(clone != NULL);
   memcpy(clone, d44, (size_t)size);
   for (p=0;p<4;p++)
   {
      int nb, na, nb2;
      fill_tone(in, 240, C, base);
      nb = opus_encode_float(en, in, 240, pkt, sizeof(pkt));
      TASK_CHECK(nb > 0);
      na = opus_decode_float(d44, pkt, nb, a, MAX_OUT, 0);
      nb2 = opus_decode_float(clone, pkt, nb, b, MAX_OUT, 0);
      TASK_CHECK(na == nb2);
      TASK_CHECK(max_abs_diff(a, b, na*C) == 0.0);
      base += 240;
   }
   free(clone);

   /* RESET_STATE must restore the new-instance state: the next packet has to
      decode exactly as it would on a freshly created decoder. */
   TASK_CHECK(opus_decoder_ctl(d44, OPUS_RESET_STATE) == OPUS_OK);
   fresh = opus_decoder_create(44100, C, &err);
   TASK_CHECK(fresh != NULL);
   fill_tone(in, 240, C, base);
   {
      int nb = opus_encode_float(en, in, 240, pkt, sizeof(pkt));
      int na, nc;
      TASK_CHECK(nb > 0);
      na = opus_decode_float(d44, pkt, nb, a, MAX_OUT, 0);
      nc = opus_decode_float(fresh, pkt, nb, c, MAX_OUT, 0);
      TASK_CHECK(na == nc);
      TASK_CHECK(max_abs_diff(a, c, na*C) == 0.0);
   }
   opus_decoder_destroy(fresh);
   opus_decoder_destroy(d44);
   opus_encoder_destroy(en);
   return 0;
}

static int clock_int_rejected(void)
{
   enum { C = 2 };
   int err;
   OpusEncoder *en;
   OpusDecoder *d44, *d48;
   OpusMSDecoder *ms44;
   unsigned char map[2] = {0, 1};
   unsigned char pkt[4000];
   static float in[240*C], ref[MAX_OUT*C];
   static opus_int16 sh[MAX_OUT*C];
   static opus_int32 i24[MAX_OUT*C];
   opus_int32 duration = 777;
   int nb;

   en = opus_encoder_create(48000, C, OPUS_APPLICATION_RESTRICTED_LOWDELAY, &err);
   TASK_CHECK(en != NULL);
   d44 = opus_decoder_create(44100, C, &err);
   TASK_CHECK(d44 != NULL);
   d48 = opus_decoder_create(48000, C, &err);
   TASK_CHECK(d48 != NULL);
   ms44 = opus_multistream_decoder_create(44100, C, 1, 1, map, &err);
   TASK_CHECK(ms44 != NULL);

   fill_tone(in, 240, C, 0);
   nb = opus_encode_float(en, in, 240, pkt, sizeof(pkt));
   TASK_CHECK(nb > 0);
   /* Establish real state, then every integer entry must refuse untouched. */
   TASK_CHECK(opus_decode_float(d44, pkt, nb, ref, MAX_OUT, 0) > 0);
   TASK_CHECK(opus_decoder_ctl(d44,
         OPUS_GET_LAST_PACKET_DURATION(&duration)) == OPUS_OK);
   TASK_CHECK(duration > 0);

   TASK_CHECK(opus_decode(d44, pkt, nb, sh, MAX_OUT, 0) == OPUS_UNIMPLEMENTED);
   TASK_CHECK(opus_decode24(d44, pkt, nb, i24, MAX_OUT, 0) == OPUS_UNIMPLEMENTED);
   TASK_CHECK(opus_multistream_decode(ms44, pkt, nb, sh, MAX_OUT, 0)
         == OPUS_UNIMPLEMENTED);
   TASK_CHECK(opus_multistream_decode24(ms44, pkt, nb, i24, MAX_OUT, 0)
         == OPUS_UNIMPLEMENTED);

   /* The float path still works, proving the refusals changed no state: the
      result matches the current clock prediction. */
   TASK_CHECK(opus_decoder_get_nb_samples(d44, pkt, nb)
         == opus_decode_float(d44, pkt, nb, ref, MAX_OUT, 0));
   TASK_CHECK(opus_multistream_decode_float(ms44, pkt, nb, ref, MAX_OUT, 0)
         > 0);
   /* Old rates keep their original rules. */
   TASK_CHECK(opus_decode(d48, pkt, nb, sh, 240, 0) == 240);

   opus_multistream_decoder_destroy(ms44);
   opus_decoder_destroy(d48);
   opus_decoder_destroy(d44);
   opus_encoder_destroy(en);
   return 0;
}

/* ---- recovery group -------------------------------------------------- */

static int clock_bad_packet_gain(void)
{
   enum { C = 1 };
   int err, p;
   OpusEncoder *en;
   OpusDecoder *d44, *clean, *gain_dec;
   unsigned char pkt[4000];
   static float in[960], a[MAX_OUT], b[MAX_OUT], ga[MAX_OUT];
   long long base = 0;
   const unsigned char malformed[3] = {0x03, 0x00, 0x00};

   en = opus_encoder_create(48000, C, OPUS_APPLICATION_RESTRICTED_LOWDELAY, &err);
   TASK_CHECK(en != NULL);
   d44 = opus_decoder_create(44100, C, &err);
   TASK_CHECK(d44 != NULL);
   clean = opus_decoder_create(44100, C, &err);
   TASK_CHECK(clean != NULL);

   for (p=0;p<5;p++)
   {
      int nb, x, y;
      fill_tone(in, 960, C, base);
      nb = opus_encode_float(en, in, 960, pkt, sizeof(pkt));
      TASK_CHECK(nb > 0);
      x = opus_decode_float(d44, pkt, nb, a, MAX_OUT, 0);
      y = opus_decode_float(clean, pkt, nb, b, MAX_OUT, 0);
      TASK_CHECK(x == y && x > 0);
      TASK_CHECK(memcmp(a, b, (size_t)x*C*sizeof(float)) == 0);
      base += 960;
   }

   /* A malformed packet is rejected; repeating it must not advance the
      clock or the FIR history either. */
   TASK_CHECK(opus_decode_float(d44, malformed, (opus_int32)sizeof(malformed),
         a, MAX_OUT, 0) == OPUS_INVALID_PACKET);
   TASK_CHECK(opus_decode_float(d44, malformed, (opus_int32)sizeof(malformed),
         a, MAX_OUT, 0) == OPUS_INVALID_PACKET);

   /* The next good packet is identical to the untouched decoder's output. */
   fill_tone(in, 960, C, base);
   {
      int nb = opus_encode_float(en, in, 960, pkt, sizeof(pkt));
      int x, y;
      TASK_CHECK(nb > 0);
      x = opus_decode_float(d44, pkt, nb, a, MAX_OUT, 0);
      y = opus_decode_float(clean, pkt, nb, b, MAX_OUT, 0);
      TASK_CHECK(x == y && x > 0);
      TASK_CHECK(memcmp(a, b, (size_t)x*C*sizeof(float)) == 0);
   }

   /* Decode gain keeps acting on the underlying codec. */
   gain_dec = opus_decoder_create(44100, C, &err);
   TASK_CHECK(gain_dec != NULL);
   {
      OpusDecoder *plain_dec = opus_decoder_create(44100, C, &err);
      opus_int32 gain = 0;
      double e_plain = 0.0, e_gain = 0.0;
      int np, ng, i;
      TASK_CHECK(plain_dec != NULL);
      TASK_CHECK(opus_decoder_ctl(gain_dec,
            OPUS_SET_GAIN(1000)) == OPUS_OK);
      TASK_CHECK(opus_decoder_ctl(gain_dec,
            OPUS_GET_GAIN(&gain)) == OPUS_OK && gain == 1000);
      fill_tone(in, 960, C, base + 960);
      {
         int nb = opus_encode_float(en, in, 960, pkt, sizeof(pkt));
         TASK_CHECK(nb > 0);
         np = opus_decode_float(plain_dec, pkt, nb, b, MAX_OUT, 0);
         ng = opus_decode_float(gain_dec, pkt, nb, ga, MAX_OUT, 0);
      }
      TASK_CHECK(np == ng && np > 0);
      for (i=0;i<np;i++)
      {
         e_plain += (double)b[i]*b[i];
         e_gain += (double)ga[i]*ga[i];
      }
      TASK_CHECK(e_gain > e_plain*1.5);
      opus_decoder_destroy(plain_dec);
   }

   /* final_range continues to reflect the underlying codec. */
   {
      opus_uint32 range = 0;
      TASK_CHECK(opus_decoder_ctl(d44,
            OPUS_GET_FINAL_RANGE(&range)) == OPUS_OK);
   }

   opus_decoder_destroy(gain_dec);
   opus_decoder_destroy(clean);
   opus_decoder_destroy(d44);
   opus_encoder_destroy(en);
   return 0;
}

/* ---- recovery group -------------------------------------------------- */

static int recovery_plc(void)
{
   enum { C = 1 };
   int err, p;
   OpusEncoder *en;
   OpusDecoder *d48, *d44;
   RefState ref;
   unsigned char pkt[4000];
   static float in[960], p48[MAX_SRC], p44[MAX_OUT], pref[MAX_OUT];
   const int ks[] = {1, 2, 6, 12};
   long long base = 0;
   opus_int32 duration = 0;

   fir_init();
   en = opus_encoder_create(48000, C, OPUS_APPLICATION_VOIP, &err);
   TASK_CHECK(en != NULL);
   d48 = opus_decoder_create(48000, C, &err);
   TASK_CHECK(d48 != NULL);
   d44 = opus_decoder_create(44100, C, &err);
   TASK_CHECK(d44 != NULL);
   ref_reset(&ref, C);

   for (p=0;p<8;p++)
   {
      int nb, n48, want;
      fill_tone(in, 960, C, base);
      nb = opus_encode_float(en, in, 960, pkt, sizeof(pkt));
      TASK_CHECK(nb > 0);
      n48 = opus_decode_float(d48, pkt, nb, p48, MAX_SRC, 0);
      TASK_CHECK(n48 == 960);
      want = ref_process(&ref, p48, n48, pref, MAX_OUT);
      TASK_CHECK(opus_decode_float(d44, pkt, nb, p44, MAX_OUT, 0) == want);
      TASK_CHECK(max_abs_diff(p44, pref, want) <= 3e-6);
      base += 960;
   }

   /* Illegal PLC requests are rejected without committing anything. */
   TASK_CHECK(opus_decode_float(d44, NULL, 0, p44, 300, 0) == OPUS_BAD_ARG);
   TASK_CHECK(opus_decode_float(d44, NULL, 0, p44, 442, 0) == OPUS_BAD_ARG);
   TASK_CHECK(opus_decode_float(d44, NULL, 0, p44, 0, 0) == OPUS_BAD_ARG);
   TASK_CHECK(opus_decode_float(d44, NULL, 0, p44, 441*13, 0) == OPUS_BAD_ARG);

   for (p=0;p<(int)(sizeof(ks)/sizeof(ks[0]));p++)
   {
      int k = ks[p];
      int n48, want, n44;
      /* Independent 48 kHz PLC, then the scalar reference conversion. */
      n48 = opus_decode_float(d48, NULL, 0, p48, 480*k, 0);
      TASK_CHECK(n48 == 480*k);
      want = ref_process(&ref, p48, n48, pref, MAX_OUT);
      TASK_CHECK(want == 441*k);
      n44 = opus_decode_float(d44, NULL, 0, p44, 441*k, 0);
      TASK_CHECK(n44 == 441*k);
      TASK_CHECK(max_abs_diff(p44, pref, n44) <= 3e-6);
      TASK_CHECK(opus_decoder_ctl(d44,
            OPUS_GET_LAST_PACKET_DURATION(&duration)) == OPUS_OK);
      TASK_CHECK(duration == 441*k);
   }

   opus_decoder_destroy(d44);
   opus_decoder_destroy(d48);
   opus_encoder_destroy(en);
   return 0;
}

static int recovery_fec(void)
{
   enum { C = 1, NPKT = 30 };
   int err, p, lost;
   OpusEncoder *en;
   OpusDecoder *d48, *d44, *dplc;
   RefState ref;
   unsigned char pkts[NPKT][4000];
   int lens[NPKT];
   static float in[960], p48[MAX_SRC], p44[MAX_OUT], pref[MAX_OUT];
   static float plc_out[MAX_OUT];
   long long base = 0;
   int fec_packet = -1;
   double fec_energy = 0.0, diff_energy = 0.0;

   fir_init();
   en = opus_encoder_create(48000, C, OPUS_APPLICATION_VOIP, &err);
   TASK_CHECK(en != NULL);
   TASK_CHECK(opus_encoder_ctl(en, OPUS_SET_INBAND_FEC(1)) == OPUS_OK);
   TASK_CHECK(opus_encoder_ctl(en, OPUS_SET_PACKET_LOSS_PERC(50)) == OPUS_OK);
   TASK_CHECK(opus_encoder_ctl(en, OPUS_SET_BITRATE(24000)) == OPUS_OK);
   d48 = opus_decoder_create(48000, C, &err);
   TASK_CHECK(d48 != NULL);
   d44 = opus_decoder_create(44100, C, &err);
   TASK_CHECK(d44 != NULL);
   dplc = opus_decoder_create(44100, C, &err);
   TASK_CHECK(dplc != NULL);
   ref_reset(&ref, C);

   for (p=0;p<NPKT;p++)
   {
      fill_tone(in, 960, C, base);
      lens[p] = opus_encode_float(en, in, 960, pkts[p], sizeof(pkts[p]));
      TASK_CHECK(lens[p] > 0);
      if (fec_packet < 0 && p >= 2
            && opus_packet_has_lbrr(pkts[p], lens[p]) > 0)
         fec_packet = p;
      base += 960;
   }
   /* Redundancy must really be present in the encoded stream. */
   TASK_CHECK(fec_packet >= 2);
   lost = fec_packet - 1;

   /* Prime all decoders with the packets before the loss. */
   for (p=0;p<lost;p++)
   {
      int n48, want;
      n48 = opus_decode_float(d48, pkts[p], lens[p], p48, MAX_SRC, 0);
      TASK_CHECK(n48 == 960);
      want = ref_process(&ref, p48, n48, pref, MAX_OUT);
      TASK_CHECK(opus_decode_float(d44, pkts[p], lens[p], p44, MAX_OUT, 0)
            == want);
      TASK_CHECK(max_abs_diff(p44, pref, want) <= 3e-6);
      TASK_CHECK(opus_decode_float(dplc, pkts[p], lens[p], plc_out, MAX_OUT, 0)
            == want);
   }

   /* Bad FEC requests are rejected before any state change. */
   TASK_CHECK(opus_decode_float(d44, pkts[fec_packet], lens[fec_packet],
         p44, 300, 1) == OPUS_BAD_ARG);
   TASK_CHECK(opus_decode_float(d44, pkts[fec_packet], lens[fec_packet],
         p44, 883, 1) == OPUS_BAD_ARG);
   TASK_CHECK(opus_decode_float(d44, pkts[fec_packet], lens[fec_packet],
         p44, 441*13, 1) == OPUS_BAD_ARG);

   /* FEC recovery of the lost frame (20 ms = 441*2 output, 480*2 source). */
   {
      int n48, want, nfec, nplc, i;
      n48 = opus_decode_float(d48, pkts[fec_packet], lens[fec_packet],
            p48, 960, 1);
      TASK_CHECK(n48 == 960);
      want = ref_process(&ref, p48, n48, pref, MAX_OUT);
      TASK_CHECK(want == 882);
      nfec = opus_decode_float(d44, pkts[fec_packet], lens[fec_packet],
            p44, 882, 1);
      TASK_CHECK(nfec == 882);
      TASK_CHECK(max_abs_diff(p44, pref, nfec) <= 3e-6);

      /* Pure PLC over the same gap must differ from the real redundancy. */
      nplc = opus_decode_float(dplc, NULL, 0, plc_out, 882, 0);
      TASK_CHECK(nplc == 882);
      for (i=0;i<882;i++)
      {
         fec_energy += (double)p44[i]*p44[i];
         diff_energy += (double)(p44[i]-plc_out[i])*(p44[i]-plc_out[i]);
      }
      TASK_CHECK(fec_energy > 1e-6 && diff_energy > 1e-6);
   }

   /* Normal decode of the FEC carrier packet shares the history and must not
      advance an extra packet's worth of time. */
   {
      int n48, want, n44;
      n48 = opus_decode_float(d48, pkts[fec_packet], lens[fec_packet],
            p48, MAX_SRC, 0);
      TASK_CHECK(n48 == 960);
      want = ref_process(&ref, p48, n48, pref, MAX_OUT);
      n44 = opus_decode_float(d44, pkts[fec_packet], lens[fec_packet],
            p44, MAX_OUT, 0);
      TASK_CHECK(n44 == want);
      TASK_CHECK(max_abs_diff(p44, pref, n44) <= 3e-6);
   }

   /* Continue normally; the cumulative clock follows the floor rule. */
   for (p=fec_packet+1;p<fec_packet+4;p++)
   {
      int n48, want, n44;
      n48 = opus_decode_float(d48, pkts[p], lens[p], p48, MAX_SRC, 0);
      TASK_CHECK(n48 == 960);
      want = ref_process(&ref, p48, n48, pref, MAX_OUT);
      n44 = opus_decode_float(d44, pkts[p], lens[p], p44, MAX_OUT, 0);
      TASK_CHECK(n44 == want);
      TASK_CHECK(max_abs_diff(p44, pref, n44) <= 3e-6);
   }
   /* From the loss onward: one FEC recovery, one normal carrier decode and
      three further packets = five 20 ms units, with no extra packet time from
      the FEC call. */
   TASK_CHECK(ref.out_count-(long long)(lost*960.0*147.0/160.0)
         == (long long)(5.0*960.0*147.0/160.0));

   opus_decoder_destroy(dplc);
   opus_decoder_destroy(d44);
   opus_decoder_destroy(d48);
   opus_encoder_destroy(en);
   return 0;
}

/* ---- multistream group ----------------------------------------------- */

static int multistream_mapping(void)
{
   enum { C = 6, STREAMS = 3, COUPLED = 1 };
   static const unsigned char mapping[C] = {2, 1, 255, 0, 3, 2};
   int err, p;
   OpusMSEncoder *en;
   OpusMSDecoder *d48, *d44;
   RefState ref;
   unsigned char pkt[8000];
   static float in[960*C], p48[960*C], p44[MAX_OUT*C], pref[MAX_OUT*C];
   /* 120-source-frame packets exercise the small-packet output remainder. */
   const int sizes[] = {120, 120, 240, 120, 960, 240, 120};
   long long base = 0;

   fir_init();
   en = opus_multistream_encoder_create(48000, C, STREAMS, COUPLED, mapping,
         OPUS_APPLICATION_RESTRICTED_LOWDELAY, &err);
   TASK_CHECK(en != NULL && err == OPUS_OK);
   TASK_CHECK(opus_multistream_encoder_ctl(en, OPUS_SET_BITRATE(96000))
         == OPUS_OK);
   d48 = opus_multistream_decoder_create(48000, C, STREAMS, COUPLED,
         mapping, &err);
   TASK_CHECK(d48 != NULL);
   d44 = opus_multistream_decoder_create(44100, C, STREAMS, COUPLED,
         mapping, &err);
   TASK_CHECK(d44 != NULL);
   {
      opus_int32 rate = 0;
      TASK_CHECK(opus_multistream_decoder_ctl(d44,
            OPUS_GET_SAMPLE_RATE(&rate)) == OPUS_OK && rate == 44100);
   }
   ref_reset(&ref, C);

   for (p=0;p<(int)(sizeof(sizes)/sizeof(sizes[0]));p++)
   {
      int L = sizes[p];
      int nb, n48, want, n44, i;
      fill_tone(in, L, C, base);
      nb = opus_multistream_encode_float(en, in, L, pkt, sizeof(pkt));
      TASK_CHECK(nb > 0);
      n48 = opus_multistream_decode_float(d48, pkt, nb, p48, 960, 0);
      TASK_CHECK(n48 == L);
      want = ref_process(&ref, p48, n48, pref, MAX_OUT);
      TASK_CHECK(want > 0);
      n44 = opus_multistream_decode_float(d44, pkt, nb, p44, MAX_OUT, 0);
      TASK_CHECK(n44 == want);
      /* Real remapped sound through the reference conversion. */
      TASK_CHECK(max_abs_diff(p44, pref, n44*C) <= 3e-6);
      /* The 255 mapping entry is silence. */
      for (i=0;i<n44;i++)
         TASK_CHECK(p44[i*C+2] == 0.0f);
      /* Mono stream 2 feeds both output channels 0 and 5. */
      for (i=0;i<n44;i++)
         TASK_CHECK(p44[i*C+0] == p44[i*C+5]);
      base += L;
   }
   TASK_CHECK(ref.out_count == (long long)(base*147/160));

   opus_multistream_decoder_destroy(d44);
   opus_multistream_decoder_destroy(d48);
   opus_multistream_encoder_destroy(en);
   return 0;
}

static int multistream_capacity_plc(void)
{
   enum { C = 6, STREAMS = 3, COUPLED = 1 };
   static const unsigned char mapping[C] = {2, 1, 255, 0, 3, 2};
   int err, p;
   OpusMSEncoder *en;
   OpusMSDecoder *d48, *d44, *dclean;
   RefState ref;
   unsigned char pkt[8000];
   static float in[240*C], p48[240*C], p44[MAX_OUT*C], pref[MAX_OUT*C];
   static float clean[MAX_OUT*C];
   long long base = 0;
   opus_int32 duration = 0;

   fir_init();
   en = opus_multistream_encoder_create(48000, C, STREAMS, COUPLED, mapping,
         OPUS_APPLICATION_RESTRICTED_LOWDELAY, &err);
   TASK_CHECK(en != NULL);
   TASK_CHECK(opus_multistream_encoder_ctl(en, OPUS_SET_BITRATE(96000))
         == OPUS_OK);
   d48 = opus_multistream_decoder_create(48000, C, STREAMS, COUPLED,
         mapping, &err);
   TASK_CHECK(d48 != NULL);
   d44 = opus_multistream_decoder_create(44100, C, STREAMS, COUPLED,
         mapping, &err);
   TASK_CHECK(d44 != NULL);
   dclean = opus_multistream_decoder_create(44100, C, STREAMS, COUPLED,
         mapping, &err);
   TASK_CHECK(dclean != NULL);
   ref_reset(&ref, C);

   for (p=0;p<8;p++)
   {
      int L = 240;
      int nb, n48, want, rc, n44, nclean;
      fill_tone(in, L, C, base);
      nb = opus_multistream_encode_float(en, in, L, pkt, sizeof(pkt));
      TASK_CHECK(nb > 0);
      n48 = opus_multistream_decode_float(d48, pkt, nb, p48, 960, 0);
      TASK_CHECK(n48 == L);
      want = ref_process(&ref, p48, n48, pref, MAX_OUT);

      rc = opus_multistream_decode_float(d44, pkt, nb, p44, want-1, 0);
      TASK_CHECK(rc == OPUS_BUFFER_TOO_SMALL);
      n44 = opus_multistream_decode_float(d44, pkt, nb, p44, MAX_OUT, 0);
      TASK_CHECK(n44 == want);
      TASK_CHECK(max_abs_diff(p44, pref, n44*C) <= 3e-6);
      nclean = opus_multistream_decode_float(dclean, pkt, nb, clean,
            MAX_OUT, 0);
      TASK_CHECK(nclean == n44);
      TASK_CHECK(max_abs_diff(p44, clean, n44*C) == 0.0);
      base += L;
   }

   /* PLC follows the 441*k convention; other sizes are bad arguments. */
   TASK_CHECK(opus_multistream_decode_float(d44, NULL, 0, p44, 300, 0)
         == OPUS_BAD_ARG);
   TASK_CHECK(opus_multistream_decode_float(d44, NULL, 0, p44, 442, 0)
         == OPUS_BAD_ARG);
   TASK_CHECK(opus_multistream_decode_float(d44, NULL, 0, p44, 441, 0)
         == 441);
   TASK_CHECK(opus_multistream_decoder_ctl(d44,
         OPUS_GET_LAST_PACKET_DURATION(&duration)) == OPUS_OK);
   TASK_CHECK(duration == 441);
   TASK_CHECK(opus_multistream_decode_float(d44, NULL, 0, p44, 882, 0)
         == 882);
   {
      int i, finite = 1;
      for (i=0;i<882*C;i++)
         if (!isfinite(p44[i]))
            finite = 0;
      TASK_CHECK(finite);
   }
   TASK_CHECK(opus_multistream_decoder_ctl(d44, OPUS_RESET_STATE)
         == OPUS_OK);

   opus_multistream_decoder_destroy(dclean);
   opus_multistream_decoder_destroy(d44);
   opus_multistream_decoder_destroy(d48);
   opus_multistream_encoder_destroy(en);
   return 0;
}

const struct task_case task_cases[] = {
   {"clock", "mixed_packets", clock_mixed_packets},
   {"clock", "long_prefix", clock_long_prefix},
   {"clock", "capacity_retry", clock_capacity_retry},
   {"clock", "clone_reset", clock_clone_reset},
   {"clock", "int_rejected", clock_int_rejected},
   {"clock", "bad_packet_gain", clock_bad_packet_gain},
   {"recovery", "plc", recovery_plc},
   {"recovery", "fec", recovery_fec},
   {"multistream", "mapping", multistream_mapping},
   {"multistream", "capacity_plc", multistream_capacity_plc},
};
const size_t task_case_count = sizeof(task_cases)/sizeof(task_cases[0]);

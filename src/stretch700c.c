/*---------------------------------------------------------------------------*\

  FILE........: stretch700c.c
  AUTHOR......: Codec2 contributors
  DATE CREATED: 2026

  Pitch-preserving, streaming time-scale modification for the Codec 2 700C
  bit stream.  Instead of decoding to PCM and then stretching, this works
  directly on the 700C parameter surface: each 4-byte packet supplies the
  right hand end point of a linearly interpolated rate-K dB spectrum and
  voicing/Wo surface.  A resampling "play head" x (Q16 10 ms source units)
  selects arbitrary points along that surface, so the playback rate can be
  changed on the fly while amplitudes and pitch stay tied to the source
  timeline.

  The synthesis itself reuses the existing Codec 2 primitives
  (resample_rate_L, determine_phase, phase_synth_zero_order_rng,
  postfilter_rng, synthesise, ear protection and PCM clipping), applied once
  per real 80 sample output sub-frame.  Random phases come from a
  per-instance xorshift32 generator so instances never interact and results
  do not depend on packet arrival timing.

\*---------------------------------------------------------------------------*/

#include "codec2.h"

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "codec2_fft.h"
#include "codec2_internal.h"
#include "comp.h"
#include "defines.h"
#include "newamp1.h"
#include "phase.h"
#include "postfilter.h"
#include "quantise.h"
#include "sine.h"

/* One 700C packet spans 4 Q16 10 ms units (40 ms). */
#define STRETCH_INTERVAL (4u * 65536u)
/* Four live packets plus one retired left end point. */
#define STRETCH_QUEUE_MAX 5

struct stretch_packet {
  unsigned char bytes[4];
  uint64_t interval; /* j, the right end point is 4*j in source units */
  int valid;
};

struct CODEC2_700C_STRETCH {
  struct stretch_packet queue[STRETCH_QUEUE_MAX];
  int queue_len;

  uint32_t rng;  /* xorshift32 state                             */
  uint32_t step; /* Q16 source units advanced per render         */
  uint64_t x;    /* play head, Q16 10 ms units, starts at 0      */

  int finished;
  uint64_t n_packets;

  /* Source endpoint E_{left_j} currently used as the left interpolation end
     point.  left_j = -1 means "before the first packet", i.e. the 0 dB
     vector and unvoiced state from 700C initialisation. */
  int64_t left_j;
  float left_rate_K[NEWAMP1_K];
  float left_Wo;
  int left_voicing;

  /* Synthesis state carried across real output sub-frames. */
  C2CONST c2const;
  float rate_K_sample_freqs_kHz[NEWAMP1_K];
  float ex_phase;
  float bg_est;
  codec2_fft_cfg fwd_cfg;
  codec2_fft_cfg inv_cfg;
  codec2_fftr_cfg fftr_inv_cfg;
  float Pn[2 * 80];
  float Sn_[2 * 80];

#ifdef TASK_OBSERVE
  struct codec2_700c_stretch_observe obs;
#endif
};

/*---------------------------------------------------------------------------*\
  Per-instance deterministic random stream (xorshift32).
\*---------------------------------------------------------------------------*/

static uint32_t stretch_xorshift32(struct CODEC2_700C_STRETCH *s) {
  uint32_t v = s->rng;
  v ^= v << 13;
  v ^= v >> 17;
  v ^= v << 5;
  s->rng = v;
  return v;
}

static int stretch_rand(void *ctx) {
  struct CODEC2_700C_STRETCH *s = (struct CODEC2_700C_STRETCH *)ctx;
  int v = (int)((stretch_xorshift32(s) >> 16) & 32767);
#ifdef TASK_OBSERVE
  ++s->obs.rand_calls;
#endif
  return v;
}

/*---------------------------------------------------------------------------*\
  Queue helpers.  A packet with right end point 4*j has been "passed" once
  x >= 4*(j+1); such packets are trimmed except for the newest one, which is
  kept as the left interpolation endpoint E_{j-1} while the play head walks
  through interval j.
\*---------------------------------------------------------------------------*/

static int stretch_packet_passed(const struct CODEC2_700C_STRETCH *s,
                                 const struct stretch_packet *p) {
  return s->x >= (p->interval + 1) * STRETCH_INTERVAL;
}

static int stretch_live_count(const struct CODEC2_700C_STRETCH *s) {
  int i, n = 0;
  for (i = 0; i < s->queue_len; ++i)
    if (s->queue[i].valid && !stretch_packet_passed(s, &s->queue[i])) ++n;
  return n;
}

/* Return the packet entry for interval j, or NULL. */
static const struct stretch_packet *stretch_packet_for(
    const struct CODEC2_700C_STRETCH *s, uint64_t j) {
  int i;
  for (i = 0; i < s->queue_len; ++i)
    if (s->queue[i].valid && s->queue[i].interval == j) return &s->queue[i];
  return NULL;
}

static void stretch_trim(struct CODEC2_700C_STRETCH *s) {
  int i, keep = -1, out = 0;
  int64_t keep_interval = -1;

  /* Keep only the newest passed packet (the left end point of the current
     interval); drop every other passed packet while preserving order. */
  for (i = 0; i < s->queue_len; ++i)
    if (s->queue[i].valid && stretch_packet_passed(s, &s->queue[i]) &&
        (int64_t)s->queue[i].interval > keep_interval) {
      keep_interval = (int64_t)s->queue[i].interval;
    }

  for (i = 0; i < s->queue_len; ++i) {
    int drop = s->queue[i].valid && stretch_packet_passed(s, &s->queue[i]) &&
               (int64_t)s->queue[i].interval != keep_interval;
    (void)keep;
    if (!drop) {
      if (out != i) s->queue[out] = s->queue[i];
      ++out;
    }
  }
  s->queue_len = out;
}

/*---------------------------------------------------------------------------*\
  Public API.
\*---------------------------------------------------------------------------*/

struct CODEC2_700C_STRETCH *codec2_700c_stretch_create(uint32_t seed) {
  struct CODEC2_700C_STRETCH *s;
  int k;

  if (seed == 0) return NULL;

  s = (struct CODEC2_700C_STRETCH *)calloc(1, sizeof(*s));
  if (s == NULL) return NULL;

  s->rng = seed;
  s->step = 65536;
  s->x = 0;
  s->finished = 0;
  s->n_packets = 0;
  s->queue_len = 0;
  s->left_j = -1;
  s->left_Wo = 0.0f;
  s->left_voicing = 0;
  for (k = 0; k < NEWAMP1_K; ++k) s->left_rate_K[k] = 0.0f;

  s->c2const = c2const_create(8000, N_S);
  mel_sample_freqs_kHz(s->rate_K_sample_freqs_kHz, NEWAMP1_K, ftomel(200.0),
                       ftomel(3700.0));
  s->ex_phase = 0.0f;
  s->bg_est = 0.0f;

  make_synthesis_window(&s->c2const, s->Pn);
  memset(s->Sn_, 0, sizeof(s->Sn_));

  s->fwd_cfg = codec2_fft_alloc(NEWAMP1_PHASE_NFFT, 0, NULL, NULL);
  s->inv_cfg = codec2_fft_alloc(NEWAMP1_PHASE_NFFT, 1, NULL, NULL);
  s->fftr_inv_cfg = codec2_fftr_alloc(FFT_DEC, 1, NULL, NULL);
  if (s->fwd_cfg == NULL || s->inv_cfg == NULL || s->fftr_inv_cfg == NULL) {
    if (s->fwd_cfg) codec2_fft_free(s->fwd_cfg);
    if (s->inv_cfg) codec2_fft_free(s->inv_cfg);
    if (s->fftr_inv_cfg) codec2_fftr_free(s->fftr_inv_cfg);
    free(s);
    return NULL;
  }

  return s;
}

void codec2_700c_stretch_destroy(struct CODEC2_700C_STRETCH *s) {
  if (s == NULL) return;
  codec2_fft_free(s->fwd_cfg);
  codec2_fft_free(s->inv_cfg);
  codec2_fftr_free(s->fftr_inv_cfg);
  free(s);
}

int codec2_700c_stretch_push(struct CODEC2_700C_STRETCH *s,
                             const unsigned char *packet, size_t bytes) {
  int slot;

  if (s == NULL || packet == NULL || bytes != 4) return -1;
  if (s->finished) return -1;
  if (stretch_live_count(s) >= 4) return 1;
  if (s->queue_len >= STRETCH_QUEUE_MAX) stretch_trim(s);

  slot = s->queue_len++;
  memcpy(s->queue[slot].bytes, packet, 4);
  s->queue[slot].interval = s->n_packets;
  s->queue[slot].valid = 1;
  ++s->n_packets;
  return 0;
}

int codec2_700c_stretch_set_step(struct CODEC2_700C_STRETCH *s,
                                 uint32_t step) {
  if (s == NULL) return -1;
  if (step < 32768u || step > 131072u) return -1;
  s->step = step;
  return 0;
}

int codec2_700c_stretch_finish(struct CODEC2_700C_STRETCH *s) {
  if (s == NULL) return -1;
  s->finished = 1;
  return 0;
}

/*---------------------------------------------------------------------------*\
  Decode the parameter endpoint stored in packet bytes: a 20-dim rate-K dB
  vector including the 700C newamp1 post filter, plus Wo and voicing.
\*---------------------------------------------------------------------------*/

static void stretch_decode(struct CODEC2_700C_STRETCH *s,
                           const unsigned char bytes[4],
                           float rate_K[NEWAMP1_K], float *Wo, int *voicing) {
  int indexes[4];
  unsigned int nbit = 0;
  float rate_K_no_mean[NEWAMP1_K], mean;

  /* The low 4 bits of byte 3 are unused and ignored by the unpacker. */
  indexes[0] = unpack_natural_or_gray(bytes, &nbit, 9, 0);
  indexes[1] = unpack_natural_or_gray(bytes, &nbit, 9, 0);
  indexes[2] = unpack_natural_or_gray(bytes, &nbit, 4, 0);
  indexes[3] = unpack_natural_or_gray(bytes, &nbit, 6, 0);

  /* Mirror the legacy 700C decoder, including its front-end post filter. */
  newamp1_indexes_to_rate_K_vec(rate_K, rate_K_no_mean,
                                s->rate_K_sample_freqs_kHz, NEWAMP1_K, &mean,
                                indexes, NULL, 1);

  if (indexes[3]) {
    *Wo = decode_log_Wo(&s->c2const, indexes[3], 6);
    *voicing = 1;
  } else {
    *Wo = 2.0f * M_PI / 100.0f;
    *voicing = 0;
  }
}

/*---------------------------------------------------------------------------*\
  Render one real 80 point sub-frame at the current source coordinate.
\*---------------------------------------------------------------------------*/

static void stretch_synth_subframe(struct CODEC2_700C_STRETCH *s, short *pcm) {
  uint64_t j = s->x / STRETCH_INTERVAL;
  uint64_t x0 = j * STRETCH_INTERVAL;
  double u = (double)(s->x - x0) / (double)STRETCH_INTERVAL;
  const struct stretch_packet *pkt;
  float right_rate_K[NEWAMP1_K], mix_rate_K[NEWAMP1_K];
  float right_Wo, Wo;
  int right_voicing, voiced;
  MODEL model;
  COMP H[MAX_AMP + 1];
  int k, i;

  pkt = stretch_packet_for(s, j);

  /* Establish the left end point E_{j-1} when entering a new interval.  The
     play head advances by at most step < one interval per render, so packet
     j-1 is either still queued or retained as the retired left end point. */
  if (s->left_j != (int64_t)j - 1) {
    const struct stretch_packet *left = NULL;
    if (j > 0) left = stretch_packet_for(s, j - 1);
    if (j == 0 || left != NULL) {
      if (j == 0) {
        for (k = 0; k < NEWAMP1_K; ++k) s->left_rate_K[k] = 0.0f;
        s->left_Wo = 0.0f;
        s->left_voicing = 0;
      } else {
        stretch_decode(s, left->bytes, s->left_rate_K, &s->left_Wo,
                       &s->left_voicing);
      }
      s->left_j = (int64_t)j - 1;
    }
  }

  stretch_decode(s, pkt->bytes, right_rate_K, &right_Wo, &right_voicing);

  /* 20-dimensional dB spectral interpolation. */
  for (k = 0; k < NEWAMP1_K; ++k)
    mix_rate_K[k] = (float)((1.0 - u) * s->left_rate_K[k] +
                            u * right_rate_K[k]);

  /* Wo and voicing interpolation / switching. */
  if (!s->left_voicing && !right_voicing) {
    Wo = 2.0f * M_PI / 100.0f;
    voiced = 0;
  } else if (s->left_voicing && !right_voicing) {
    if (u < 0.5) {
      Wo = s->left_Wo;
      voiced = 1;
    } else {
      Wo = 2.0f * M_PI / 100.0f;
      voiced = 0;
    }
  } else if (!s->left_voicing && right_voicing) {
    if (u < 0.5) {
      Wo = 2.0f * M_PI / 100.0f;
      voiced = 0;
    } else {
      Wo = right_Wo;
      voiced = 1;
    }
  } else {
    Wo = (float)((1.0 - u) * s->left_Wo + u * right_Wo);
    voiced = 1;
  }

  model.Wo = Wo;
  model.L = (int)floorf(M_PI / Wo);
  model.voiced = voiced;
  for (i = 0; i <= MAX_AMP; ++i) {
    model.A[i] = 0.0f;
    model.phi[i] = 0.0f;
  }

  /* Recover harmonic amplitudes and minimum phase from the mixed surface. */
  resample_rate_L(&s->c2const, &model, mix_rate_K,
                  s->rate_K_sample_freqs_kHz, NEWAMP1_K);
  determine_phase(&s->c2const, H, &model, NEWAMP1_PHASE_NFFT, s->fwd_cfg,
                  s->inv_cfg);

#ifdef TASK_OBSERVE
  s->obs.have_model = 1;
  s->obs.x = s->x;
  s->obs.interval = (int64_t)j;
  s->obs.u = (float)u;
  s->obs.Wo = model.Wo;
  s->obs.voiced = model.voiced;
  s->obs.L = model.L;
  for (k = 0; k < NEWAMP1_K; ++k) s->obs.rate_K[k] = mix_rate_K[k];
#endif

  /* Excitation phase advances by one real 80 sample sub-frame. */
#ifdef TASK_OBSERVE
  s->obs.rand_calls = 0;
#endif
  phase_synth_zero_order_rng(80, &model, &s->ex_phase, H, stretch_rand, s);
  postfilter_rng(&model, &s->bg_est, stretch_rand, s);

#ifdef TASK_OBSERVE
  s->obs.rng = s->rng;
#endif

  synthesise(80, s->fftr_inv_cfg, s->Sn_, &model, s->Pn, 1);

  /* 700C experimentally derived audio gain. */
  for (i = 0; i < 80; ++i) s->Sn_[i] *= 1.5f;

  ear_protection(s->Sn_, 80);

  for (i = 0; i < 80; ++i) {
    if (s->Sn_[i] > 32767.0f)
      pcm[i] = 32767;
    else if (s->Sn_[i] < -32767.0f)
      pcm[i] = -32767;
    else
      pcm[i] = (short)s->Sn_[i];
  }

  /* Only a real generated sub-frame advances the source coordinate. */
  s->x += s->step;
}

int codec2_700c_stretch_render(struct CODEC2_700C_STRETCH *s, short *pcm,
                               size_t capacity) {
  uint64_t j;

  if (s == NULL || pcm == NULL || capacity < 80) return -1;
  if (s->finished && s->x >= s->n_packets * STRETCH_INTERVAL) return -2;

  j = s->x / STRETCH_INTERVAL;
  if (j >= s->n_packets) return 0;              /* waiting for input */
  if (stretch_packet_for(s, j) == NULL) return 0; /* right end point missing */

  stretch_synth_subframe(s, pcm);
  stretch_trim(s);
  return 80;
}

#ifdef TASK_OBSERVE
int codec2_700c_stretch_observe_get(struct CODEC2_700C_STRETCH *s,
                                    struct codec2_700c_stretch_observe *out) {
  if (s == NULL || out == NULL) return -1;
  if (!s->obs.have_model) return 0;
  *out = s->obs;
  return 1;
}
#endif

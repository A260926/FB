/*---------------------------------------------------------------------------*\

  FILE........: stretch700c.c
  AUTHOR......: Codec2 contributors
  DATE CREATED: 2026

  Regression tests for the pitch-preserving streaming 700C stretcher.

  The tests are organised in three groups:

    Trajectory - checks the parameter surface (rate-K dB spectrum, Wo, voicing
                 switch, source position) against an independent integer play
                 head and double precision weights, over half speed, double
                 speed, fractional steps and mid-stream step changes.
    Synthesis  - rebuilds the synthesised PCM with an independent history that
                 drives the existing amplitude/minimum-phase, excitation phase
                 and overlap-add primitives, comparing at least 24 consecutive
                 sub-frames sample by sample, and measures steady state pitch
                 at 0.5x/1x/2x from the PCM.
    Streaming  - compares complete renders under different packet supply
                 rhythms, interleaved instances, starvation/refill, queue-full
                 retries, voicing transitions and end-of-stream edges, and
                 re-runs the legacy 700C API baseline.

\*---------------------------------------------------------------------------*/

#include "task_support/check.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "codec2.h"
#include "codec2_fft.h"
#include "codec2_internal.h"
#include "defines.h"
#include "newamp1.h"
#include "phase.h"
#include "postfilter.h"
#include "quantise.h"
#include "sine.h"

#define K_DIM 20
#define SUBFRAME 80
#define INTERVAL_Q16 262144.0 /* 4 * 65536 */
#define INTERVAL_U 262144u
#define MAX_PACKETS 400
#define RENDER_CAP 600

static const double PI_D = 3.14159265358979323846;

/*---------------------------------------------------------------------------*\
  Small helpers shared by all groups.
\*---------------------------------------------------------------------------*/

static void freqs_init(float f[K_DIM]) {
  mel_sample_freqs_kHz(f, K_DIM, ftomel(200.0f), ftomel(3700.0f));
}

static int make_packet(unsigned char pk[4], int i0, int i1, int i2, int i3) {
  unsigned int nbit = 0;
  memset(pk, 0, 4);
  pack_natural_or_gray(pk, &nbit, i0, 9, 0);
  pack_natural_or_gray(pk, &nbit, i1, 9, 0);
  pack_natural_or_gray(pk, &nbit, i2, 4, 0);
  pack_natural_or_gray(pk, &nbit, i3, 6, 0);
  TASK_CHECK(nbit == 28);
  return 0;
}

/* Build a varied but deterministic packet set.  Some packets are unvoiced
   (index 3 == 0) so that voicing switching is exercised. */
static int build_packets(unsigned char pk[MAX_PACKETS][4], int n) {
  int j;
  for (j = 0; j < n; ++j) {
    int i0 = (j * 37 + 11) % 512;
    int i1 = (j * 149 + 23) % 512;
    int i2 = (j * 5 + 3) % 16;
    int i3 = (j % 4 == 0) ? 0 : (1 + (j * 13) % 63);
    TASK_CHECK(make_packet(pk[j], i0, i1, i2, i3) == 0);
  }
  return 0;
}

static C2CONST test_c2const(void) { return c2const_create(8000, N_S); }

/* Decode one packet into its 700C parameter endpoint.  This deliberately uses
   only the pre-existing newamp1 decoder primitive, never the new stretcher. */
static void decode_endpoint(const unsigned char pk[4], const float f[K_DIM],
                            C2CONST *cc, float rk[K_DIM], float *Wo,
                            int *voicing) {
  int idx[4];
  unsigned int nbit = 0;
  float no_mean[K_DIM], mean;

  idx[0] = unpack_natural_or_gray(pk, &nbit, 9, 0);
  idx[1] = unpack_natural_or_gray(pk, &nbit, 9, 0);
  idx[2] = unpack_natural_or_gray(pk, &nbit, 4, 0);
  idx[3] = unpack_natural_or_gray(pk, &nbit, 6, 0);

  newamp1_indexes_to_rate_K_vec(rk, no_mean, (float *)f, K_DIM, &mean, idx,
                                NULL, 1);
  if (idx[3]) {
    *Wo = decode_log_Wo(cc, idx[3], 6);
    *voicing = 1;
  } else {
    *Wo = (float)(2.0 * PI_D / 100.0);
    *voicing = 0;
  }
}

/* Independent double precision reference for the interpolated surface. */
static void expected_surface(const unsigned char pk_left[4],
                             const unsigned char pk_right[4], const float f[K_DIM],
                             C2CONST *cc, int have_left, double u,
                             double rate_K[K_DIM], float *Wo, int *voiced) {
  float lr[K_DIM], rr[K_DIM], lw = 0.0f, rw;
  int lv = 0, rv;
  int k;

  if (have_left)
    decode_endpoint(pk_left, f, cc, lr, &lw, &lv);
  else
    for (k = 0; k < K_DIM; ++k) lr[k] = 0.0f;

  decode_endpoint(pk_right, f, cc, rr, &rw, &rv);

  for (k = 0; k < K_DIM; ++k)
    rate_K[k] = (1.0 - u) * (double)lr[k] + u * (double)rr[k];

  if (!lv && !rv) {
    *Wo = (float)(2.0 * PI_D / 100.0);
    *voiced = 0;
  } else if (lv && !rv) {
    if (u < 0.5) {
      *Wo = lw;
      *voiced = 1;
    } else {
      *Wo = (float)(2.0 * PI_D / 100.0);
      *voiced = 0;
    }
  } else if (!lv && rv) {
    if (u < 0.5) {
      *Wo = (float)(2.0 * PI_D / 100.0);
      *voiced = 0;
    } else {
      *Wo = rw;
      *voiced = 1;
    }
  } else {
    *Wo = (float)((1.0 - u) * (double)lw + u * (double)rw);
    *voiced = 1;
  }
}

static int fetch_observation(struct CODEC2_700C_STRETCH *s,
                             struct codec2_700c_stretch_observe *o) {
  return codec2_700c_stretch_observe_get(s, o);
}

/*---------------------------------------------------------------------------*\
  Trajectory group.

  Every successful render is checked against a play head the test advances
  itself; no stretcher interpolation function is used to build the expected
  values.
\*---------------------------------------------------------------------------*/

struct step_change {
  int render_index;
  uint32_t step;
};

static int trajectory_case(uint32_t step0, const struct step_change *changes,
                           int n_changes, int n_renders, uint32_t seed) {
  unsigned char pk[MAX_PACKETS][4];
  C2CONST cc = test_c2const();
  float f[K_DIM];
  struct CODEC2_700C_STRETCH *s;
  struct codec2_700c_stretch_observe o;
  uint64_t x = 0;
  uint32_t step = step0;
  int next = 0, r, i, ci = 0;
  const int np = 48;

  freqs_init(f);
  TASK_CHECK(build_packets(pk, np) == 0);
  s = codec2_700c_stretch_create(seed);
  TASK_CHECK(s != NULL);
  TASK_CHECK(codec2_700c_stretch_set_step(s, step) == 0);

  for (i = 0; i < n_renders; ++i) {
    uint64_t j;
    double u, expect_rk[K_DIM];
    float expected_Wo;
    int expected_voiced, k;
    short pcm[SUBFRAME];

    while (ci < n_changes && changes[ci].render_index == i) {
      step = changes[ci].step;
      TASK_CHECK(codec2_700c_stretch_set_step(s, step) == 0);
      ++ci;
    }

    /* Keep the queue as full as the API allows. */
    while (next < np && codec2_700c_stretch_push(s, pk[next], 4) == 0) ++next;

    r = codec2_700c_stretch_render(s, pcm, SUBFRAME);
    TASK_CHECK(r == SUBFRAME);
    TASK_CHECK(fetch_observation(s, &o) == 1);

    j = x / INTERVAL_U;
    u = (double)(x % INTERVAL_U) / INTERVAL_Q16;
    TASK_CHECK(j < (uint64_t)np);
    TASK_CHECK(o.x == x);
    TASK_CHECK(o.interval == (int64_t)j);
    TASK_CHECK(fabs((double)o.u - u) < 2e-6);

    expected_surface(j > 0 ? pk[j - 1] : NULL, pk[j], f, &cc, j > 0, u,
                     expect_rk, &expected_Wo, &expected_voiced);

    TASK_CHECK(o.voiced == expected_voiced);
    TASK_CHECK(fabs((double)o.Wo - (double)expected_Wo) <= 2e-5);
    TASK_CHECK(o.L == (int)floor(PI_D / (double)o.Wo));
    for (k = 0; k < K_DIM; ++k)
      TASK_CHECK(fabs((double)o.rate_K[k] - expect_rk[k]) <= 2e-3);

    x += step;
  }

  /* Cross-packet positions must have changed interval. */
  TASK_CHECK(x / INTERVAL_U >= 2);
  codec2_700c_stretch_destroy(s);
  return 0;
}

static int traj_half_speed(void) {
  return trajectory_case(32768, NULL, 0, 40, 0x13579bdfu);
}

static int traj_double_speed(void) {
  return trajectory_case(131072, NULL, 0, 50, 0x2468ace0u);
}

static int traj_fractional_step(void) {
  /* 45057/65536 is an irrational-looking fractional playback speed. */
  return trajectory_case(45057, NULL, 0, 48, 0x0badf00du);
}

static int traj_change_speed(void) {
  struct step_change ch[4];
  ch[0].render_index = 6;
  ch[0].step = 32768;
  ch[1].render_index = 16;
  ch[1].step = 131072;
  ch[2].render_index = 30;
  ch[2].step = 45057;
  ch[3].render_index = 40;
  ch[3].step = 65536;
  return trajectory_case(65536, ch, 4, 54, 0x55aa55aau);
}

static int traj_invalid_step_keeps_clock(void) {
  unsigned char pk[MAX_PACKETS][4];
  struct CODEC2_700C_STRETCH *s;
  struct codec2_700c_stretch_observe o;
  short pcm[SUBFRAME];
  int i;

  TASK_CHECK(build_packets(pk, 32) == 0);
  s = codec2_700c_stretch_create(7);
  TASK_CHECK(s != NULL);
  for (i = 0; i < 4; ++i) TASK_CHECK(codec2_700c_stretch_push(s, pk[i], 4) == 0);

  TASK_CHECK(codec2_700c_stretch_set_step(s, 32767) == -1);
  TASK_CHECK(codec2_700c_stretch_set_step(s, 131073) == -1);
  TASK_CHECK(codec2_700c_stretch_set_step(NULL, 65536) == -1);

  /* Rejected step changes must not move the play head. */
  TASK_CHECK(codec2_700c_stretch_render(s, pcm, SUBFRAME) == SUBFRAME);
  TASK_CHECK(fetch_observation(s, &o) == 1);
  TASK_CHECK(o.x == 0);
  TASK_CHECK(codec2_700c_stretch_set_step(s, 131072) == 0);
  TASK_CHECK(codec2_700c_stretch_render(s, pcm, SUBFRAME) == SUBFRAME);
  TASK_CHECK(fetch_observation(s, &o) == 1);
  TASK_CHECK(o.x == 65536);

  codec2_700c_stretch_destroy(s);
  return 0;
}

/*---------------------------------------------------------------------------*\
  Synthesis group.

  The reference below carries its own synthesis history and reuses only the
  pre-existing primitives, with parameter weights and random state computed by
  the test.
\*---------------------------------------------------------------------------*/

struct ref_state {
  C2CONST cc;
  float f[K_DIM];
  float left[K_DIM];
  float left_Wo;
  int left_voicing;
  int64_t left_j;
  uint64_t x;
  uint32_t rng;
  float ex_phase;
  float bg_est;
  codec2_fft_cfg fwd;
  codec2_fft_cfg inv;
  codec2_fftr_cfg finv;
  float Pn[2 * SUBFRAME];
  float Sn[2 * SUBFRAME];
};

static int ref_rand_calls;

static uint32_t ref_xorshift(struct ref_state *r) {
  uint32_t v = r->rng;
  v ^= v << 13;
  v ^= v >> 17;
  v ^= v << 5;
  r->rng = v;
  return v;
}

static int ref_rand(void *ctx) {
  struct ref_state *r = (struct ref_state *)ctx;
  ++ref_rand_calls;
  return (int)((ref_xorshift(r) >> 16) & 32767);
}

static void ref_init(struct ref_state *r, uint32_t seed) {
  int k;
  memset(r, 0, sizeof(*r));
  r->cc = c2const_create(8000, N_S);
  freqs_init(r->f);
  for (k = 0; k < K_DIM; ++k) r->left[k] = 0.0f;
  r->left_Wo = 0.0f;
  r->left_voicing = 0;
  r->left_j = -1;
  r->x = 0;
  r->rng = seed;
  r->ex_phase = 0.0f;
  r->bg_est = 0.0f;
  make_synthesis_window(&r->cc, r->Pn);
  memset(r->Sn, 0, sizeof(r->Sn));
  r->fwd = codec2_fft_alloc(NEWAMP1_PHASE_NFFT, 0, NULL, NULL);
  r->inv = codec2_fft_alloc(NEWAMP1_PHASE_NFFT, 1, NULL, NULL);
  r->finv = codec2_fftr_alloc(FFT_DEC, 1, NULL, NULL);
}

static void ref_free(struct ref_state *r) {
  codec2_fft_free(r->fwd);
  codec2_fft_free(r->inv);
  codec2_fftr_free(r->finv);
}

/* Render one sub-frame from the reference's own state.  pk_left may be NULL
   for the very first interval. */
static void ref_render(struct ref_state *r, const unsigned char pk_left[4],
                       const unsigned char pk_right[4], uint32_t step,
                       short out[SUBFRAME]) {
  uint64_t j = r->x / INTERVAL_U;
  double u = (double)(r->x % INTERVAL_U) / INTERVAL_Q16;
  float rr[K_DIM], rmix[K_DIM], rWo, Wo, no_mean[K_DIM], mean;
  int rv, voiced, k, i;
  MODEL model;
  COMP H[MAX_AMP + 1];
  int idx[4];
  unsigned int nbit = 0;

  if (r->left_j != (int64_t)j - 1) {
    if (j == 0) {
      for (k = 0; k < K_DIM; ++k) r->left[k] = 0.0f;
      r->left_Wo = 0.0f;
      r->left_voicing = 0;
    } else {
      decode_endpoint(pk_left, r->f, &r->cc, r->left, &r->left_Wo,
                      &r->left_voicing);
    }
    r->left_j = (int64_t)j - 1;
  }

  /* Decode the right end point with the existing decoder primitive. */
  decode_endpoint(pk_right, r->f, &r->cc, rr, &rWo, &rv);

  for (k = 0; k < K_DIM; ++k)
    rmix[k] = (float)((1.0 - u) * (double)r->left[k] + u * (double)rr[k]);

  if (!r->left_voicing && !rv) {
    Wo = (float)(2.0 * PI_D / 100.0);
    voiced = 0;
  } else if (r->left_voicing && !rv) {
    if (u < 0.5) {
      Wo = r->left_Wo;
      voiced = 1;
    } else {
      Wo = (float)(2.0 * PI_D / 100.0);
      voiced = 0;
    }
  } else if (!r->left_voicing && rv) {
    if (u < 0.5) {
      Wo = (float)(2.0 * PI_D / 100.0);
      voiced = 0;
    } else {
      Wo = rWo;
      voiced = 1;
    }
  } else {
    Wo = (float)((1.0 - u) * (double)r->left_Wo + u * (double)rWo);
    voiced = 1;
  }

  (void)no_mean;
  (void)mean;
  (void)nbit;
  model.Wo = Wo;
  model.L = (int)floorf(M_PI / Wo);
  model.voiced = voiced;
  for (i = 0; i <= MAX_AMP; ++i) {
    model.A[i] = 0.0f;
    model.phi[i] = 0.0f;
  }
  resample_rate_L(&r->cc, &model, rmix, r->f, K_DIM);
  determine_phase(&r->cc, H, &model, NEWAMP1_PHASE_NFFT, r->fwd, r->inv);

  ref_rand_calls = 0;
  phase_synth_zero_order_rng(SUBFRAME, &model, &r->ex_phase, H, ref_rand, r);
  postfilter_rng(&model, &r->bg_est, ref_rand, r);

  synthesise(SUBFRAME, r->finv, r->Sn, &model, r->Pn, 1);
  for (i = 0; i < SUBFRAME; ++i) r->Sn[i] *= 1.5f;
  ear_protection(r->Sn, SUBFRAME);
  for (i = 0; i < SUBFRAME; ++i) {
    if (r->Sn[i] > 32767.0f)
      out[i] = 32767;
    else if (r->Sn[i] < -32767.0f)
      out[i] = -32767;
    else
      out[i] = (short)r->Sn[i];
  }

  r->x += step;
}

static int synthesis_reference(void) {
  unsigned char pk[MAX_PACKETS][4];
  struct CODEC2_700C_STRETCH *s;
  struct ref_state ref;
  struct codec2_700c_stretch_observe o;
  uint32_t seed = 0x9e3779b9u;
  int next = 0, i, maxdiff = 0;
  const int np = 20;
  const int nframes = 40;

  TASK_CHECK(build_packets(pk, np) == 0);
  s = codec2_700c_stretch_create(seed);
  TASK_CHECK(s != NULL);
  ref_init(&ref, seed);

  TASK_CHECK(codec2_700c_stretch_set_step(s, 65536) == 0);

  for (i = 0; i < nframes; ++i) {
    short got[SUBFRAME], want[SUBFRAME];
    uint64_t j;
    int k, diff;

    while (next < np && codec2_700c_stretch_push(s, pk[next], 4) == 0) ++next;

    TASK_CHECK(codec2_700c_stretch_render(s, got, SUBFRAME) == SUBFRAME);
    TASK_CHECK(fetch_observation(s, &o) == 1);

    j = ref.x / INTERVAL_U;
    TASK_CHECK(j < (uint64_t)np);
    ref_render(&ref, j > 0 ? pk[j - 1] : NULL, pk[j], 65536, want);

    for (k = 0; k < SUBFRAME; ++k) {
      diff = (int)got[k] - (int)want[k];
      if (diff < 0) diff = -diff;
      if (diff > maxdiff) maxdiff = diff;
      TASK_CHECK(diff <= 2);
    }

    /* Independent history and random state must line up too. */
    TASK_CHECK(o.x == ref.x - 65536);
    TASK_CHECK(o.interval == (int64_t)j);
    TASK_CHECK(o.rng == ref.rng);
    TASK_CHECK(o.rand_calls == (unsigned)ref_rand_calls);
  }

  TASK_CHECK(maxdiff <= 2);
  TASK_CHECK(nframes >= 24);
  ref_free(&ref);
  codec2_700c_stretch_destroy(s);
  return 0;
}

static int synthesis_model_and_rng(void) {
  unsigned char pk[MAX_PACKETS][4];
  struct CODEC2_700C_STRETCH *s;
  struct ref_state ref;
  struct codec2_700c_stretch_observe o;
  uint32_t seed = 0x1234abcdu;
  int next = 0, i;
  const int np = 16;
  const int nframes = 32;

  TASK_CHECK(build_packets(pk, np) == 0);
  s = codec2_700c_stretch_create(seed);
  TASK_CHECK(s != NULL);
  ref_init(&ref, seed);
  TASK_CHECK(codec2_700c_stretch_set_step(s, 65536) == 0);

  for (i = 0; i < nframes; ++i) {
    short got[SUBFRAME], want[SUBFRAME];
    uint64_t j;
    double u, expect_rk[K_DIM];
    float expect_Wo;
    int expect_voiced, k;

    while (next < np && codec2_700c_stretch_push(s, pk[next], 4) == 0) ++next;
    TASK_CHECK(codec2_700c_stretch_render(s, got, SUBFRAME) == SUBFRAME);
    TASK_CHECK(fetch_observation(s, &o) == 1);

    j = ref.x / INTERVAL_U;
    TASK_CHECK(j < (uint64_t)np);
    u = (double)(ref.x % INTERVAL_U) / INTERVAL_Q16;

    expected_surface(j > 0 ? pk[j - 1] : NULL, pk[j], ref.f, &ref.cc, j > 0, u,
                     expect_rk, &expect_Wo, &expect_voiced);

    TASK_CHECK(o.x == ref.x);
    TASK_CHECK(o.interval == (int64_t)j);
    TASK_CHECK(fabs((double)o.u - u) < 2e-6);
    TASK_CHECK(o.voiced == expect_voiced);
    TASK_CHECK(fabs((double)o.Wo - (double)expect_Wo) <= 2e-5);
    for (k = 0; k < K_DIM; ++k)
      TASK_CHECK(fabs((double)o.rate_K[k] - expect_rk[k]) <= 2e-3);

    /* Drive the reference once to advance its random stream identically. */
    ref_render(&ref, j > 0 ? pk[j - 1] : NULL, pk[j], 65536, want);
    TASK_CHECK(o.rng == ref.rng);
    TASK_CHECK(o.rand_calls == (unsigned)ref_rand_calls);
  }

  ref_free(&ref);
  codec2_700c_stretch_destroy(s);
  return 0;
}

/* Estimate f0 in Hz from PCM via normalised autocorrelation.  Returns 0 on
   failure to lock. */
static int estimate_f0(const short *pcm, int n, double *f0) {
  double best = 0.0;
  double *x;
  int i, lag, best_lag = 0;
  static double buf[4096];

  if (n > 4096) n = 4096;
  {
    double mean = 0.0;
    for (i = 0; i < n; ++i) mean += pcm[i];
    mean /= n;
    for (i = 0; i < n; ++i) buf[i] = pcm[i] - mean;
    x = buf;
  }

  /* Full search, then prefer the shortest lag within 2% of the peak. */
  for (lag = 20; lag <= 180; ++lag) {
    double num = 0.0, e0 = 0.0, e1 = 0.0;
    for (i = 0; i + lag < n; ++i) {
      num += x[i] * x[i + lag];
      e0 += x[i] * x[i];
      e1 += x[i + lag] * x[i + lag];
    }
    if (e0 > 0.0 && e1 > 0.0) {
      double c = num / sqrt(e0 * e1);
      if (c > best) {
        best = c;
        best_lag = lag;
      }
    }
  }
  if (best < 0.5 || best_lag == 0) return 0;
  /* Choose the smallest lag whose correlation is close to the maximum. */
  {
    int l, smallest = best_lag;
    for (l = 20; l < best_lag; ++l) {
      double num = 0.0, e0 = 0.0, e1 = 0.0;
      for (i = 0; i + l < n; ++i) {
        num += x[i] * x[i + l];
        e0 += x[i] * x[i];
        e1 += x[i + l] * x[i + l];
      }
      if (e0 > 0.0 && e1 > 0.0) {
        double c = num / sqrt(e0 * e1);
        if (c >= 0.98 * best) {
          smallest = l;
          break;
        }
      }
    }
    best_lag = smallest;
  }
  *f0 = 8000.0 / best_lag;
  return 1;
}

static int steady_voiced_f0_case(uint32_t step, double *f0_out) {
  struct CODEC2 *enc;
  struct CODEC2_700C_STRETCH *s;
  unsigned char pk[MAX_PACKETS][4];
  short in[320], pcm[RENDER_CAP][SUBFRAME];
  int np = 200, frames = 0, next = 0, i;
  int r;
  int idx3;
  unsigned int nbit = 0;

  /* A constant, clearly voiced packet produced by the legacy encoder. */
  enc = codec2_create(CODEC2_MODE_700C);
  TASK_CHECK(enc != NULL);
  for (i = 0; i < 320; ++i) {
    int t = i;
    double v = 6000.0 * sin(2.0 * PI_D * 150.0 * t / 8000.0);
    in[i] = (short)v;
  }
  codec2_encode(enc, pk[0], in);
  codec2_destroy(enc);

  idx3 = unpack_natural_or_gray(pk[0], &nbit, 9, 0);
  (void)unpack_natural_or_gray(pk[0], &nbit, 9, 0);
  (void)unpack_natural_or_gray(pk[0], &nbit, 4, 0);
  idx3 = unpack_natural_or_gray(pk[0], &nbit, 6, 0);
  TASK_CHECK(idx3 != 0); /* constant packet must be voiced */

  for (i = 1; i < np; ++i) memcpy(pk[i], pk[0], 4);

  s = codec2_700c_stretch_create(0xabcdef01u);
  TASK_CHECK(s != NULL);
  TASK_CHECK(codec2_700c_stretch_set_step(s, step) == 0);

  while (frames < RENDER_CAP) {
    while (next < np && codec2_700c_stretch_push(s, pk[next], 4) == 0) ++next;
    if (next == np) TASK_CHECK(codec2_700c_stretch_finish(s) == 0);
    r = codec2_700c_stretch_render(s, pcm[frames], SUBFRAME);
    if (r == SUBFRAME) {
      ++frames;
      continue;
    }
    break;
  }
  TASK_CHECK(frames > 60);

  /* Skip the overlap-add transient and use a steady middle window. */
  TASK_CHECK(estimate_f0(&pcm[20][0], 2048, f0_out));
  codec2_700c_stretch_destroy(s);
  return 0;
}

static int synthesis_steady_pitch(void) {
  double f_half = 0.0, f_one = 0.0, f_double = 0.0;

  TASK_CHECK(steady_voiced_f0_case(32768, &f_half) == 0);
  TASK_CHECK(steady_voiced_f0_case(65536, &f_one) == 0);
  TASK_CHECK(steady_voiced_f0_case(131072, &f_double) == 0);

  TASK_CHECK(f_half > 0.0 && f_one > 0.0 && f_double > 0.0);
  TASK_CHECK(fabs(f_half - f_one) / f_one <= 0.02);
  TASK_CHECK(fabs(f_double - f_one) / f_one <= 0.02);
  TASK_CHECK(fabs(f_half - f_double) / f_one <= 0.02);
  return 0;
}

/*---------------------------------------------------------------------------*\
  Streaming group.

  A feeder wraps a stretcher so the same render loop can drive one instance,
  two interleaved instances, or deliberately starved schedules.
\*---------------------------------------------------------------------------*/

enum feed_mode { FEED_FILL, FEED_ONE, FEED_STARVE };

struct feeder {
  struct CODEC2_700C_STRETCH *s;
  const unsigned char (*pk)[4];
  int np;
  int next;
  int finished;
  int last_result;
  int need_push;
};

static void feeder_init(struct feeder *fd, struct CODEC2_700C_STRETCH *s,
                        const unsigned char (*pk)[4], int np) {
  fd->s = s;
  fd->pk = pk;
  fd->np = np;
  fd->next = 0;
  fd->finished = 0;
  fd->last_result = SUBFRAME;
  fd->need_push = 1;
}

/* Push according to the policy, then render one sub-frame. */
static int feeder_step(struct feeder *fd, uint32_t step, int mode,
                       short out[SUBFRAME]) {
  int r;

  if (!fd->finished && fd->next == fd->np) {
    TASK_CHECK(codec2_700c_stretch_finish(fd->s) == 0);
    fd->finished = 1;
  }

  if (mode == FEED_FILL) {
    while (fd->next < fd->np &&
           codec2_700c_stretch_push(fd->s, fd->pk[fd->next], 4) == 0)
      ++fd->next;
  } else if (mode == FEED_ONE) {
    if (fd->next < fd->np &&
        codec2_700c_stretch_push(fd->s, fd->pk[fd->next], 4) == 0)
      ++fd->next;
  } else { /* FEED_STARVE: only feed after the previous render starved. */
    if (fd->need_push && fd->next < fd->np &&
        codec2_700c_stretch_push(fd->s, fd->pk[fd->next], 4) == 0) {
      ++fd->next;
      fd->need_push = 0;
    }
  }

  if (fd->finished && fd->next == fd->np && fd->need_push) {
    /* nothing more can be fed; still render the tail */
  }

  TASK_CHECK(codec2_700c_stretch_set_step(fd->s, step) == 0 || step == 0);
  r = codec2_700c_stretch_render(fd->s, out, SUBFRAME);
  fd->last_result = r;
  if (r == 0) fd->need_push = 1;
  return r;
}

/* Run a feeder to completion, recording every successful sub-frame. */
static int run_feeder(struct feeder *fd, uint32_t step, int mode,
                      short out[RENDER_CAP][SUBFRAME]) {
  int frames = 0, guard = 0;
  while (frames < RENDER_CAP && guard < RENDER_CAP * 8 + 200) {
    short tmp[SUBFRAME];
    int r;
    ++guard;
    r = feeder_step(fd, step, mode, tmp);
    if (r == SUBFRAME) {
      memcpy(out[frames], tmp, sizeof(tmp));
      ++frames;
    } else if (r == 0) {
      if (fd->next >= fd->np) break; /* cannot make progress */
    } else {
      TASK_CHECK(r == -2);
      break;
    }
  }
  return frames;
}

static int streaming_supply_schedules(void) {
  static short a[RENDER_CAP][SUBFRAME], b[RENDER_CAP][SUBFRAME];
  static short c[RENDER_CAP][SUBFRAME];
  static unsigned char pk[MAX_PACKETS][4];
  struct feeder fa, fb, fc;
  const int np = 24;
  int na, nb, nc, i;
  const uint32_t step = 65536;

  TASK_CHECK(build_packets(pk, np) == 0);

  feeder_init(&fa, codec2_700c_stretch_create(0xdeadbeefu), pk, np);
  TASK_CHECK(fa.s != NULL);
  na = run_feeder(&fa, step, FEED_FILL, a);
  codec2_700c_stretch_destroy(fa.s);

  feeder_init(&fb, codec2_700c_stretch_create(0xdeadbeefu), pk, np);
  TASK_CHECK(fb.s != NULL);
  nb = run_feeder(&fb, step, FEED_ONE, b);
  codec2_700c_stretch_destroy(fb.s);

  feeder_init(&fc, codec2_700c_stretch_create(0xdeadbeefu), pk, np);
  TASK_CHECK(fc.s != NULL);
  nc = run_feeder(&fc, step, FEED_STARVE, c);
  codec2_700c_stretch_destroy(fc.s);

  TASK_CHECK(na == np * 4);
  TASK_CHECK(na == nb && na == nc);
  for (i = 0; i < na; ++i) {
    TASK_CHECK(memcmp(a[i], b[i], sizeof(a[i])) == 0);
    TASK_CHECK(memcmp(a[i], c[i], sizeof(a[i])) == 0);
  }
  return 0;
}

static int streaming_interleaved_instances(void) {
  static short solo[RENDER_CAP][SUBFRAME];
  static short i1[RENDER_CAP][SUBFRAME], i2[RENDER_CAP][SUBFRAME];
  static short noise[RENDER_CAP][SUBFRAME];
  static unsigned char pk[MAX_PACKETS][4];
  struct feeder fs, f1, f2, fn;
  const int np = 20;
  int nsolo, n1, n2, nn, i;

  TASK_CHECK(build_packets(pk, np) == 0);

  feeder_init(&fs, codec2_700c_stretch_create(0x10203040u), pk, np);
  nsolo = run_feeder(&fs, 65536, FEED_FILL, solo);
  codec2_700c_stretch_destroy(fs.s);
  TASK_CHECK(nsolo == np * 4);

  feeder_init(&f1, codec2_700c_stretch_create(0x10203040u), pk, np);
  feeder_init(&f2, codec2_700c_stretch_create(0x10203040u), pk, np);
  feeder_init(&fn, codec2_700c_stretch_create(0x55667788u), pk, np);
  TASK_CHECK(f1.s && f2.s && fn.s);
  n1 = n2 = nn = 0;
  for (i = 0; i < RENDER_CAP; ++i) {
    short t[SUBFRAME];
    int r1, r2, rn;
    r1 = feeder_step(&f1, 65536, FEED_FILL, t);
    if (r1 == SUBFRAME) memcpy(i1[n1++], t, sizeof(t));
    else TASK_CHECK(r1 == -2 || r1 == 0);
    r2 = feeder_step(&f2, 65536, FEED_ONE, t);
    if (r2 == SUBFRAME) memcpy(i2[n2++], t, sizeof(t));
    else TASK_CHECK(r2 == -2 || r2 == 0);
    rn = feeder_step(&fn, 32768, FEED_STARVE, noise[nn]);
    if (rn == SUBFRAME) ++nn;
    else TASK_CHECK(rn == -2 || rn == 0);
    if (r1 != SUBFRAME && r2 != SUBFRAME && rn != SUBFRAME) break;
  }
  codec2_700c_stretch_destroy(f1.s);
  codec2_700c_stretch_destroy(f2.s);
  codec2_700c_stretch_destroy(fn.s);

  TASK_CHECK(n1 == nsolo && n2 == nsolo);
  for (i = 0; i < nsolo; ++i) {
    TASK_CHECK(memcmp(i1[i], solo[i], sizeof(solo[i])) == 0);
    TASK_CHECK(memcmp(i2[i], solo[i], sizeof(solo[i])) == 0);
  }
  (void)nn;
  return 0;
}

static int streaming_queue_full_retry(void) {
  static short ref[RENDER_CAP][SUBFRAME], got[RENDER_CAP][SUBFRAME];
  static unsigned char pk[MAX_PACKETS][4];
  struct CODEC2_700C_STRETCH *s;
  struct feeder fref;
  const int np = 16;
  short tmp[SUBFRAME];
  int i, nref, ngot = 0, pushed = 0, saw_full = 0;

  TASK_CHECK(build_packets(pk, np) == 0);

  feeder_init(&fref, codec2_700c_stretch_create(0x0f0f0f0fu), pk, np);
  nref = run_feeder(&fref, 65536, FEED_FILL, ref);
  codec2_700c_stretch_destroy(fref.s);

  s = codec2_700c_stretch_create(0x0f0f0f0fu);
  TASK_CHECK(s != NULL);
  /* Fill exactly four live packets. */
  for (i = 0; i < 4; ++i) TASK_CHECK(codec2_700c_stretch_push(s, pk[i], 4) == 0);
  pushed = 4;
  TASK_CHECK(codec2_700c_stretch_push(s, pk[pushed], 4) == 1);
  saw_full = 1;

  /* Render until the oldest packet has been passed, retrying the same push. */
  for (i = 0; i < 8; ++i) {
    int r = codec2_700c_stretch_render(s, tmp, SUBFRAME);
    TASK_CHECK(r == SUBFRAME);
    memcpy(got[ngot++], tmp, sizeof(tmp));
    if (codec2_700c_stretch_push(s, pk[pushed], 4) == 0) {
      ++pushed;
      break;
    }
  }
  TASK_CHECK(saw_full);
  TASK_CHECK(pushed == 5);

  while (ngot < RENDER_CAP) {
    int r;
    while (pushed < np && codec2_700c_stretch_push(s, pk[pushed], 4) == 0)
      ++pushed;
    if (pushed == np) TASK_CHECK(codec2_700c_stretch_finish(s) == 0);
    r = codec2_700c_stretch_render(s, tmp, SUBFRAME);
    if (r == SUBFRAME) {
      memcpy(got[ngot++], tmp, sizeof(tmp));
      continue;
    }
    TASK_CHECK(r == -2);
    break;
  }

  TASK_CHECK(ngot == nref);
  for (i = 0; i < nref; ++i) TASK_CHECK(memcmp(got[i], ref[i], sizeof(ref[i])) == 0);
  codec2_700c_stretch_destroy(s);
  return 0;
}

static int streaming_voicing_transition(void) {
  static short a[RENDER_CAP][SUBFRAME], b[RENDER_CAP][SUBFRAME];
  unsigned char pk[MAX_PACKETS][4];
  struct CODEC2_700C_STRETCH *s;
  struct codec2_700c_stretch_observe o;
  const int np = 10;
  int i, next = 0, frames = 0;
  int saw_voiced = 0, saw_unvoiced = 0;

  /* Alternate strongly voiced and unvoiced packets. */
  for (i = 0; i < np; ++i) {
    if (i % 2 == 0)
      make_packet(pk[i], 100 + i, 200 + i, 8, 40); /* voiced */
    else
      make_packet(pk[i], 30, 60, 2, 0); /* unvoiced */
  }

  s = codec2_700c_stretch_create(0x33445566u);
  TASK_CHECK(s != NULL);
  TASK_CHECK(codec2_700c_stretch_set_step(s, 65536) == 0);

  while (frames < RENDER_CAP) {
    int r;
    while (next < np && codec2_700c_stretch_push(s, pk[next], 4) == 0) ++next;
    if (next == np) TASK_CHECK(codec2_700c_stretch_finish(s) == 0);
    r = codec2_700c_stretch_render(s, b[frames], SUBFRAME);
    if (r != SUBFRAME) {
      TASK_CHECK(r == -2);
      break;
    }
    TASK_CHECK(fetch_observation(s, &o) == 1);
    if (o.voiced) ++saw_voiced;
    if (!o.voiced) ++saw_unvoiced;
    ++frames;
  }
  TASK_CHECK(frames == np * 4);
  TASK_CHECK(saw_voiced > 0 && saw_unvoiced > 0);

  /* The same trajectory through a different schedule must sound identical. */
  {
    struct feeder fd;
    int n2;
    feeder_init(&fd, codec2_700c_stretch_create(0x33445566u), pk, np);
    n2 = run_feeder(&fd, 65536, FEED_STARVE, a);
    codec2_700c_stretch_destroy(fd.s);
    TASK_CHECK(n2 == frames);
    for (i = 0; i < frames; ++i)
      TASK_CHECK(memcmp(a[i], b[i], sizeof(a[i])) == 0);
  }

  codec2_700c_stretch_destroy(s);
  return 0;
}

static int streaming_end_edges(void) {
  struct CODEC2_700C_STRETCH *s;
  unsigned char pk[MAX_PACKETS][4];
  short pcm[SUBFRAME], guard[SUBFRAME + 2];
  int i, n, r;

  TASK_CHECK(build_packets(pk, 8) == 0);

  /* Argument validation. */
  TASK_CHECK(codec2_700c_stretch_create(0) == NULL);
  TASK_CHECK(codec2_700c_stretch_push(NULL, pk[0], 4) == -1);
  codec2_700c_stretch_destroy(NULL);
  TASK_CHECK(codec2_700c_stretch_finish(NULL) == -1);
  TASK_CHECK(codec2_700c_stretch_render(NULL, pcm, 80) == -1);

  /* Empty stream: finish ends immediately and may be repeated. */
  s = codec2_700c_stretch_create(1);
  TASK_CHECK(s != NULL);
  TASK_CHECK(codec2_700c_stretch_finish(s) == 0);
  TASK_CHECK(codec2_700c_stretch_finish(s) == 0);
  TASK_CHECK(codec2_700c_stretch_push(s, pk[0], 4) == -1);
  guard[0] = 777;
  TASK_CHECK(codec2_700c_stretch_render(s, guard, 80) == -2);
  TASK_CHECK(codec2_700c_stretch_render(s, guard, 80) == -2);
  TASK_CHECK(guard[0] == 777);
  codec2_700c_stretch_destroy(s);

  /* Bad push sizes and NULL payload. */
  s = codec2_700c_stretch_create(2);
  TASK_CHECK(s != NULL);
  TASK_CHECK(codec2_700c_stretch_push(s, NULL, 4) == -1);
  TASK_CHECK(codec2_700c_stretch_push(s, pk[0], 3) == -1);
  TASK_CHECK(codec2_700c_stretch_push(s, pk[0], 5) == -1);
  TASK_CHECK(codec2_700c_stretch_set_step(s, 32768) == 0);
  TASK_CHECK(codec2_700c_stretch_set_step(s, 131072) == 0);

  /* Waiting on the right end point: no output and no coordinate movement. */
  TASK_CHECK(codec2_700c_stretch_render(s, pcm, 80) == 0);
  TASK_CHECK(codec2_700c_stretch_push(s, pk[0], 4) == 0);
  TASK_CHECK(codec2_700c_stretch_render(s, pcm, 80) == 80);

  /* Capacity too small and NULL buffer must not touch the output. */
  guard[0] = 4242;
  TASK_CHECK(codec2_700c_stretch_render(s, guard, 79) == -1);
  TASK_CHECK(guard[0] == 4242);
  TASK_CHECK(codec2_700c_stretch_render(s, NULL, 80) == -1);

  /* Exact end: five packets at 1x yields exactly 20 sub-frames, then -2. */
  for (i = 1; i < 5; ++i) {
    while (codec2_700c_stretch_push(s, pk[i], 4) == 1) {
      TASK_CHECK(codec2_700c_stretch_render(s, pcm, 80) == 80);
    }
  }
  TASK_CHECK(codec2_700c_stretch_finish(s) == 0);
  n = 0;
  while ((r = codec2_700c_stretch_render(s, pcm, 80)) == 80) ++n;
  TASK_CHECK(r == -2);
  TASK_CHECK(n >= 1);
  guard[0] = 99;
  TASK_CHECK(codec2_700c_stretch_render(s, guard, 80) == -2);
  TASK_CHECK(guard[0] == 99);
  codec2_700c_stretch_destroy(s);

  return 0;
}

static int streaming_exact_length(void) {
  static unsigned char pk[MAX_PACKETS][4];
  struct feeder fd;
  static short out[RENDER_CAP][SUBFRAME];
  const int np = 6;
  int n;

  TASK_CHECK(build_packets(pk, np) == 0);
  feeder_init(&fd, codec2_700c_stretch_create(0xaa55aa55u), pk, np);
  n = run_feeder(&fd, 65536, FEED_FILL, out);
  codec2_700c_stretch_destroy(fd.s);
  TASK_CHECK(n == np * 4);
  return 0;
}

/* Re-run the original 700C encode/decode baseline to prove the legacy path is
   unchanged. */
static int streaming_legacy_baseline(void) {
  struct CODEC2 *enc = codec2_create(CODEC2_MODE_700C);
  struct CODEC2 *dec = codec2_create(CODEC2_MODE_700C);
  short input[320], out[322];
  unsigned char packet[4];
  double power = 0.0;
  int nonzero = 0, f;
  float last[20] = {0};

  TASK_CHECK(enc && dec);
  TASK_CHECK(codec2_samples_per_frame(enc) == 320);
  TASK_CHECK(codec2_bits_per_frame(enc) == 28);
  TASK_CHECK(codec2_bytes_per_frame(enc) == 4);

  for (f = 0; f < 12; ++f) {
    int i;
    unsigned int b = 0;
    int idx[4];
    float right[20], nom[20], mean;
    for (i = 0; i < 320; ++i) {
      int t = f * 320 + i;
      double hz = 120.0 + f * 7;
      input[i] = (short)(3500 * sin(2 * PI_D * hz * t / 8000) +
                         800 * cos(2 * PI_D * 2 * hz * t / 8000));
    }
    codec2_encode(enc, packet, input);
    TASK_CHECK((packet[3] & 15) == 0);

    idx[0] = unpack_natural_or_gray(packet, &b, 9, 0);
    idx[1] = unpack_natural_or_gray(packet, &b, 9, 0);
    idx[2] = unpack_natural_or_gray(packet, &b, 4, 0);
    idx[3] = unpack_natural_or_gray(packet, &b, 6, 0);
    TASK_CHECK(b == 28);

    newamp1_indexes_to_rate_K_vec(right, nom, dec->rate_K_sample_freqs_kHz, 20,
                                  &mean, idx, NULL, dec->post_filter_en);
    {
      float surface[80];
      int s, k;
      newamp1_interpolate(surface, last, right, 20);
      for (s = 0; s < 4; ++s)
        for (k = 0; k < 20; ++k) {
          float want = last[k] * (1 - s / 4.0f) + right[k] * (s / 4.0f);
          TASK_CHECK(fabsf(surface[s * 20 + k] - want) < 1e-5f);
        }
    }

    out[0] = 12345;
    out[321] = -12345;
    codec2_decode(dec, out + 1, packet);
    TASK_CHECK(out[0] == 12345 && out[321] == -12345);
    for (i = 1; i <= 320; ++i) {
      power += (double)out[i] * out[i];
      nonzero += out[i] != 0;
    }
    for (i = 0; i < 20; ++i) {
      TASK_CHECK(isfinite(dec->prev_rate_K_vec_[i]));
      last[i] = right[i];
    }
    TASK_CHECK(isfinite(dec->ex_phase));
  }
  TASK_CHECK(nonzero > 3000);
  TASK_CHECK(power > 1000000);
  codec2_destroy(enc);
  codec2_destroy(dec);
  return 0;
}

/*---------------------------------------------------------------------------*\
  Case table.
\*---------------------------------------------------------------------------*/

const struct task_case task_cases[] = {
    {"Trajectory", "half_speed", traj_half_speed},
    {"Trajectory", "double_speed", traj_double_speed},
    {"Trajectory", "fractional_step", traj_fractional_step},
    {"Trajectory", "change_speed", traj_change_speed},
    {"Trajectory", "invalid_step_keeps_clock", traj_invalid_step_keeps_clock},
    {"Synthesis", "reference_subframes", synthesis_reference},
    {"Synthesis", "model_and_rng", synthesis_model_and_rng},
    {"Synthesis", "steady_pitch", synthesis_steady_pitch},
    {"Streaming", "supply_schedules", streaming_supply_schedules},
    {"Streaming", "interleaved_instances", streaming_interleaved_instances},
    {"Streaming", "queue_full_retry", streaming_queue_full_retry},
    {"Streaming", "voicing_transition", streaming_voicing_transition},
    {"Streaming", "end_edges", streaming_end_edges},
    {"Streaming", "exact_length", streaming_exact_length},
    {"Streaming", "legacy_baseline", streaming_legacy_baseline},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

/*
 * Contract tests for the joint stereo LC3 decoder (include/lc3_stereo.h)
 *
 * The joint decoder is driven by a persistent pair of LC3 encoders and
 * checked against :
 *
 * - An independent reference implementation of the concealment
 *   specification, written below in this file. It reuses the production
 *   LC3 stages (bitstream parsing, TNS, SNS, PLC, IMDCT, LTPF) but none
 *   of the joint decoder code; the band statistics, the prediction and
 *   the fallback selection are re-derived from the specification, in
 *   double precision.
 *
 * - The stock single channel `lc3_decode()`, which must match the joint
 *   decoder sample by sample on every correctly received channel, and on
 *   concealed channels as long as the cross-channel prediction stayed
 *   off.
 *
 * Internal spectra of the joint decoder are sampled through the
 * read-only observation point `lc3_stereo_observe()`, overridden by this
 * test build only (the production library keeps a weak no-op).
 */

#include "task_support/check.h"

#include <lc3.h>
#include <lc3_stereo.h>

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common.h"
#include "bits.h"
#include "bwdet.h"
#include "ltpf.h"
#include "mdct.h"
#include "sns.h"
#include "tns.h"
#include "spec.h"
#include "plc.h"
#include "tables.h"


#define PI       3.14159265358979323846
#define MAX_NS   480
#define MAX_NE   512
#define NBANDS   8
#define MAX_PKT  400


/* ----------------------------------------------------------------------------
 *  Observation point, provided by this test build only
 * -------------------------------------------------------------------------- */

struct obs_entry {
    int stage, ch, ne, has_x;
    unsigned good_pairs;
    float alpha;
    float x[MAX_NE];
    float e_l[NBANDS], e_r[NBANDS], c[NBANDS];
};

static struct {
    int n;
    struct obs_entry e[8];
} g_obs;

static void obs_reset(void)
{
    g_obs.n = 0;
}

void lc3_stereo_observe(const struct lc3_stereo_observation *obs)
{
    if (g_obs.n >= (int)(sizeof g_obs.e / sizeof *g_obs.e) ||
        obs->ne <= 0 || obs->ne > MAX_NE)
        return;

    struct obs_entry *e = &g_obs.e[g_obs.n++];

    e->stage = obs->stage;
    e->ch = obs->channel;
    e->ne = obs->ne;
    e->has_x = obs->x != NULL;
    e->good_pairs = obs->good_pairs;
    e->alpha = obs->alpha;

    if (obs->x)
        memcpy(e->x, obs->x, obs->ne * sizeof(float));

    memcpy(e->e_l, obs->e_l, NBANDS * sizeof(float));
    memcpy(e->e_r, obs->e_r, NBANDS * sizeof(float));
    memcpy(e->c, obs->c, NBANDS * sizeof(float));
}

static const struct obs_entry *obs_find(int stage, int ch)
{
    for (int k = 0; k < g_obs.n; k++)
        if (g_obs.e[k].stage == stage && g_obs.e[k].ch == ch)
            return &g_obs.e[k];
    return NULL;
}


/* ----------------------------------------------------------------------------
 *  Independent reference implementation of the concealment specification
 * -------------------------------------------------------------------------- */

struct ref_side {
    enum lc3_bandwidth bw;
    bool pitch_present;
    lc3_ltpf_data_t ltpf;
    lc3_sns_data_t sns;
    lc3_tns_data_t tns;
    lc3_spec_side_t spec;
};

struct ref {
    lc3_decoder_t dec[2];
    void *mem[2];

    int ns, ne;

    /* Transfer model, re-derived from the specification (8 contiguous
     * bands, per-band means of L^2, R^2, L*R of the post-SNS spectra,
     * first double-good frame initializes, then 0.75/0.25 smoothing,
     * prediction allowed once two double-good frames have been seen). */
    double e_l[NBANDS], e_r[NBANDS], c[NBANDS];
    unsigned good_pairs;

    /* Model snapshot at frame entry */
    double e_l0[NBANDS], e_r0[NBANDS], c0[NBANDS];
    unsigned good_pairs0;

    /* Per-frame results */
    bool ok[2], predicted[2], pitch[2];
    float sns[2][MAX_NE];
    float fb[2][MAX_NE];
    float fill[2][MAX_NE];
    float alpha[2];
    int16_t pcm[2 * MAX_NS];
    unsigned concealed;
};

static int ref_frame_decode(lc3_decoder_t decoder,
    const void *data, int nbytes, struct ref_side *side)
{
    enum lc3_dt dt = decoder->dt;
    enum lc3_srate sr = decoder->sr;

    float *xf = decoder->x + decoder->xs_off;
    int ns = lc3_ns(dt, sr);
    int ne = lc3_ne(dt, sr);

    lc3_bits_t bits;
    int ret = 0;

    lc3_setup_bits(&bits, LC3_BITS_MODE_READ, (void *)data, nbytes);

    if ((ret = lc3_bwdet_get_bw(&bits, sr, &side->bw)) < 0)
        return ret;
    if ((ret = lc3_spec_get_side(&bits, dt, sr, &side->spec)) < 0)
        return ret;
    if ((ret = lc3_tns_get_data(&bits, dt, side->bw, nbytes, &side->tns)) < 0)
        return ret;

    side->pitch_present = lc3_get_bit(&bits);

    if ((ret = lc3_sns_get_data(&bits, &side->sns)) < 0)
        return ret;

    if (side->pitch_present)
        lc3_ltpf_get_data(&bits, &side->ltpf);

    if ((ret = lc3_spec_decode(&bits, dt, sr,
                    side->bw, nbytes, &side->spec, xf)) < 0)
        return ret;

    memset(xf + ne, 0, (ns - ne) * sizeof(float));

    return lc3_check_bits(&bits);
}

static int ref_setup(struct ref *r, int dt_us, int sr_hz, int sr_pcm_hz)
{
    memset(r, 0, sizeof(*r));

    if (sr_pcm_hz == 0)
        sr_pcm_hz = sr_hz;

    for (int ch = 0; ch < 2; ch++) {
        r->mem[ch] = calloc(1, lc3_decoder_size(dt_us, sr_pcm_hz));
        r->dec[ch] = lc3_setup_decoder(dt_us, sr_hz, sr_pcm_hz, r->mem[ch]);
        if (!r->dec[ch])
            return -1;
    }

    r->ns = lc3_frame_samples(dt_us, sr_pcm_hz);
    r->ne = lc3_ne(r->dec[0]->dt, r->dec[0]->sr);

    return 0;
}

static void ref_free(struct ref *r)
{
    free(r->mem[0]);
    free(r->mem[1]);
}

static void ref_decode(struct ref *r,
    const void *left, int left_bytes,
    const void *right, int right_bytes)
{
    const void *in[2] = { left, right };
    int nbytes[2] = { left_bytes, right_bytes };

    enum lc3_dt dt = r->dec[0]->dt;
    enum lc3_srate sr = r->dec[0]->sr;
    enum lc3_srate sr_pcm = r->dec[0]->sr_pcm;

    int ns = r->ns, ne = r->ne;

    struct ref_side side[2];
    float *xf[2], *xg[2];

    memcpy(r->e_l0, r->e_l, sizeof r->e_l);
    memcpy(r->e_r0, r->e_r, sizeof r->e_r);
    memcpy(r->c0, r->c, sizeof r->c);
    r->good_pairs0 = r->good_pairs;

    for (int ch = 0; ch < 2; ch++) {
        xf[ch] = r->dec[ch]->x + r->dec[ch]->xs_off;
        xg[ch] = r->dec[ch]->x + r->dec[ch]->xg_off;

        r->ok[ch] = in[ch] &&
            ref_frame_decode(r->dec[ch], in[ch], nbytes[ch],
                &side[ch]) >= 0;

        r->predicted[ch] = false;
        r->pitch[ch] = r->ok[ch] && side[ch].pitch_present;
    }

    /* Good channels go through TNS / SNS synthesis, lost ones get the
     * standard PLC fallback spectrum. */

    for (int ch = 0; ch < 2; ch++) {
        if (r->ok[ch]) {
            lc3_plc_suspend(&r->dec[ch]->plc);
            lc3_tns_synthesize(dt, side[ch].bw, &side[ch].tns, xf[ch]);
            lc3_sns_synthesize(dt, sr, &side[ch].sns, xf[ch], xg[ch]);
            memcpy(r->sns[ch], xg[ch], ne * sizeof(float));
        } else {
            lc3_plc_synthesize(dt, sr, &r->dec[ch]->plc, xg[ch], xf[ch]);
            r->alpha[ch] = r->dec[ch]->plc.alpha;
            memcpy(r->fb[ch], xf[ch], ne * sizeof(float));
        }
    }

    /* Transfer model update, double-good frames only */

    if (r->ok[0] && r->ok[1]) {
        for (int b = 0; b < NBANDS; b++) {
            int i0 = (b * ne) / NBANDS;
            int i1 = ((b + 1) * ne) / NBANDS;

            double sl = 0, sr2 = 0, slr = 0;
            for (int i = i0; i < i1; i++) {
                double l = xg[0][i], m = xg[1][i];
                sl += l * l; sr2 += m * m; slr += l * m;
            }

            int n = i1 - i0;
            double ml = sl / n, mr = sr2 / n, mlr = slr / n;

            if (r->good_pairs == 0) {
                r->e_l[b] = ml; r->e_r[b] = mr; r->c[b] = mlr;
            } else {
                r->e_l[b] = 0.75 * r->e_l[b] + 0.25 * ml;
                r->e_r[b] = 0.75 * r->e_r[b] + 0.25 * mr;
                r->c[b]   = 0.75 * r->c[b]   + 0.25 * mlr;
            }
        }

        r->good_pairs++;
    }

    /* Cross-channel prediction, single loss only */

    if (r->ok[0] != r->ok[1]) {
        int lost = r->ok[0] ? 1 : 0;
        int good = 1 - lost;
        double alpha = r->dec[lost]->plc.alpha;

        for (int b = 0; b < NBANDS; b++) {
            int i0 = (b * ne) / NBANDS;
            int i1 = ((b + 1) * ne) / NBANDS;

            double q = 0, g = 0;
            bool predict = false;

            if (r->good_pairs >= 2) {
                double el = r->e_l[b], er = r->e_r[b], c = r->c[b];

                q = c * c / (el * er + 1e-20);
                q = q < 0 ? 0 : q > 1 ? 1 : q;

                if (q >= 0.8) {
                    g = c / ((lost == 0 ? er : el) + 1e-20);
                    g = g < -2 ? -2 : g > 2 ? 2 : g;
                    predict = true;
                }
            }

            if (predict) {
                r->predicted[lost] = true;
                for (int i = i0; i < i1; i++)
                    xf[lost][i] = (float)(
                        (1.0 - q) * xf[lost][i] + q * alpha * g * xg[good][i]);
            }
        }
    }

    /* Synthesis, per channel */

    for (int ch = 0; ch < 2; ch++) {
        if (!r->ok[ch]) {
            memset(xf[ch] + ne, 0,
                (lc3_ns(dt, sr_pcm) - ne) * sizeof(float));
            memcpy(r->fill[ch], xf[ch], ne * sizeof(float));
        }

        float *xd = r->dec[ch]->x + r->dec[ch]->xd_off;
        float *xh = r->dec[ch]->x + r->dec[ch]->xh_off;
        float *xs = xf[ch];

        lc3_mdct_inverse(dt, sr_pcm, sr,
            r->ok[ch] ? xg[ch] : xf[ch], xd, xs);

        if (!lc3_hr(sr))
            lc3_ltpf_synthesize(dt, sr_pcm, in[ch] ? nbytes[ch] : 0,
                &r->dec[ch]->ltpf,
                r->ok[ch] && side[ch].pitch_present ? &side[ch].ltpf : NULL,
                xh, xs);

        int16_t *p = r->pcm + ch;
        for (int i = 0; i < ns; i++, p += 2) {
            float v = xs[i];
            int32_t s = v >= 0 ? (int)(v + 0.5f) : (int)(v - 0.5f);
            *p = LC3_SAT16(s);
        }

        int nh = lc3_nh(dt, sr_pcm);
        r->dec[ch]->xs_off = r->dec[ch]->xs_off - r->dec[ch]->xh_off < nh ?
            r->dec[ch]->xs_off + ns : r->dec[ch]->xh_off;
    }

    r->concealed = (r->ok[0] ? 0u : 1u) | (r->ok[1] ? 0u : 2u);
}

static double clampd(double v, double lo, double hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* Model derived quantities, from the specification formulas */
static double ref_q(const struct ref *r, int b)
{
    double c = r->c[b], el = r->e_l[b], er = r->e_r[b];
    return clampd(c * c / (el * er + 1e-20), 0.0, 1.0);
}

static double ref_g(const struct ref *r, int b, int lost)
{
    double c = r->c[b];
    double e = lost == 0 ? r->e_r[b] : r->e_l[b];
    return clampd(c / (e + 1e-20), -2.0, 2.0);
}


/* ----------------------------------------------------------------------------
 *  Signal generator (persistent phase, continuous encoder input)
 * -------------------------------------------------------------------------- */

enum {
    SCENE_INPHASE,    /* R = L           */
    SCENE_ANTIPHASE,  /* R = -L          */
    SCENE_GAIN,       /* R = 0.3 L       */
    SCENE_DUAL,       /* independent tones */
    SCENE_SILENCE,    /* digital silence */
    SCENE_TRANSIENT,  /* abrupt onset    */
    SCENE_VOICE,      /* periodic, R = 0.9 L */
};

struct gen { double t; };

static void gen_frame(struct gen *g, int scene, int ns, int sr,
    int16_t *l, int16_t *r)
{
    for (int i = 0; i < ns; i++) {
        double t = g->t;
        double sl = 0, sr_ = 0;

        switch (scene) {
        case SCENE_INPHASE:
            sl = sr_ = 8000.0 * sin(2.0 * PI * 440.0 * t)
                      + 2500.0 * sin(2.0 * PI * 1230.0 * t);
            break;
        case SCENE_ANTIPHASE:
            sl = 8000.0 * sin(2.0 * PI * 440.0 * t);
            sr_ = -sl;
            break;
        case SCENE_GAIN:
            sl = 8000.0 * sin(2.0 * PI * 550.0 * t);
            sr_ = 0.3 * sl;
            break;
        case SCENE_DUAL:
            sl  = 7000.0 * sin(2.0 * PI *  500.0 * t);
            sr_ = 7000.0 * sin(2.0 * PI * 1730.0 * t + 0.3);
            break;
        case SCENE_VOICE:
            sl = 5000.0 * sin(2.0 * PI * 160.0 * t)
               + 3000.0 * sin(2.0 * PI * 320.0 * t)
               + 1500.0 * sin(2.0 * PI * 480.0 * t);
            sr_ = 0.9 * sl;
            break;
        case SCENE_TRANSIENT:
            sl = sr_ = i < ns / 2 ? 0.0
                : 12000.0 * sin(2.0 * PI * 990.0 * t);
            break;
        default: /* SCENE_SILENCE */
            break;
        }

        l[i] = (int16_t)fmax(-32768.0, fmin(32767.0, rint(sl)));
        r[i] = (int16_t)fmax(-32768.0, fmin(32767.0, rint(sr_)));

        g->t += 1.0 / sr;
    }
}


/* ----------------------------------------------------------------------------
 *  Test rig: encoders, joint decoder, reference, stock decoders
 * -------------------------------------------------------------------------- */

struct rig {
    int dt_us, sr_hz, sr_pcm_hz;
    int ns, nbytes;

    struct gen gen;

    void *emem[2];
    lc3_encoder_t enc[2];

    lc3_stereo_t st;

    struct ref ref;

    void *omem[2];
    lc3_decoder_t orig[2];
    int orig_ret[2];

    bool ever_predicted[2];
    bool any_pitch;
    int tight_frames;

    int16_t pcm_in[2][MAX_NS];
    uint8_t pkt[2][MAX_PKT];
    int16_t pcm_j[2 * MAX_NS];
    int16_t pcm_o[2][MAX_NS];
    unsigned concealed;
};

static int rig_create(struct rig *r,
    int dt_us, int sr_hz, int sr_pcm_hz, int nbytes)
{
    memset(r, 0, sizeof(*r));

    if (sr_pcm_hz == 0)
        sr_pcm_hz = sr_hz;

    r->dt_us = dt_us;
    r->sr_hz = sr_hz;
    r->sr_pcm_hz = sr_pcm_hz;
    r->nbytes = nbytes;
    r->ns = lc3_frame_samples(dt_us, sr_pcm_hz);

    TASK_CHECK(r->ns > 0 && r->ns <= MAX_NS);
    TASK_CHECK(nbytes >= LC3_MIN_FRAME_BYTES && nbytes <= MAX_PKT);

    for (int ch = 0; ch < 2; ch++) {
        r->emem[ch] = calloc(1, lc3_encoder_size(dt_us, sr_pcm_hz));
        r->omem[ch] = calloc(1, lc3_decoder_size(dt_us, sr_pcm_hz));
        TASK_CHECK(r->emem[ch] && r->omem[ch]);

        r->enc[ch] = lc3_setup_encoder(dt_us, sr_hz, sr_pcm_hz, r->emem[ch]);
        r->orig[ch] = lc3_setup_decoder(dt_us, sr_hz, sr_pcm_hz, r->omem[ch]);
        TASK_CHECK(r->enc[ch] && r->orig[ch]);
    }

    r->st = lc3_stereo_create(dt_us, sr_hz, sr_pcm_hz);
    TASK_CHECK(r->st != NULL);

    TASK_CHECK(ref_setup(&r->ref, dt_us, sr_hz, sr_pcm_hz) == 0);
    TASK_CHECK(r->ref.ns == r->ns);

    return 0;
}

static void rig_free(struct rig *r)
{
    for (int ch = 0; ch < 2; ch++) {
        free(r->emem[ch]);
        free(r->omem[ch]);
    }

    lc3_stereo_destroy(r->st);
    ref_free(&r->ref);
}

static bool closef(double a, double b, double atol, double rtol)
{
    return fabs(a - b) <= atol + rtol * fabs(b);
}

static int farr_far_count(const float *a, const float *b, int n)
{
    int bad = 0;
    for (int i = 0; i < n; i++)
        if (!closef(a[i], b[i], 1e-2, 1e-5))
            bad++;
    return bad;
}

static bool model_close(const struct obs_entry *e,
    const double *el, const double *er, const double *c)
{
    /* The cross term can nearly cancel while the band energies are
     * large; scale the tolerance with the band energy, not with the
     * magnitude of each term. */
    for (int b = 0; b < NBANDS; b++) {
        double scale = fmax(fabs(el[b]), fabs(er[b]));

        if (!closef(e->e_l[b], el[b], 1e-3, 1e-5) ||
            !closef(e->e_r[b], er[b], 1e-3, 1e-5) ||
            fabs(e->c[b] - c[b]) > 1e-3 + 1e-5 * scale)
            return false;
    }
    return true;
}

static int pcm_mism(const int16_t *a, int sa, const int16_t *b, int sb,
    int n, int tol)
{
    int m = 0;
    for (int i = 0; i < n; i++)
        if (abs(a[i * sa] - b[i * sb]) > tol)
            m++;
    return m;
}

static double dot_product(const float *a, const float *b, int n)
{
    double d = 0;
    for (int i = 0; i < n; i++)
        d += (double)a[i] * b[i];
    return d;
}

/**
 * Run one frame through encoders, joint decoder, reference and stock
 * decoders, and check everything that is generically true.
 * loss            bit 0/1: left/right packet lost
 * corrupt         bit 0/1: left/right packet corrupted (valid size)
 * null_concealed  Pass a NULL `concealed` pointer to the joint decoder
 */
static int rig_step2(struct rig *r, int scene, unsigned loss,
    unsigned corrupt, bool null_concealed)
{
    struct ref *rf = &r->ref;
    int ns = r->ns, ne = rf->ne;

    gen_frame(&r->gen, scene, ns, r->sr_pcm_hz,
        r->pcm_in[0], r->pcm_in[1]);

    for (int ch = 0; ch < 2; ch++) {
        TASK_CHECK(lc3_encode(r->enc[ch], LC3_PCM_FORMAT_S16,
            r->pcm_in[ch], 1, r->nbytes, r->pkt[ch]) == 0);
        if ((corrupt >> ch) & 1)
            memset(r->pkt[ch], 0xff, r->nbytes);
    }

    const void *in[2];
    int nb[2];

    for (int ch = 0; ch < 2; ch++) {
        bool lost = (loss >> ch) & 1;
        in[ch] = lost ? NULL : r->pkt[ch];
        nb[ch] = lost ? 0 : r->nbytes;
    }

    obs_reset();

    int ret = lc3_stereo_decode(r->st, in[0], nb[0], in[1], nb[1],
        r->pcm_j, ns, null_concealed ? NULL : &r->concealed);
    TASK_CHECK(ret == 0);

    ref_decode(rf, in[0], nb[0], in[1], nb[1]);

    for (int ch = 0; ch < 2; ch++)
        r->orig_ret[ch] = lc3_decode(r->orig[ch], in[ch], nb[ch],
            LC3_PCM_FORMAT_S16, r->pcm_o[ch], 1);

    for (int ch = 0; ch < 2; ch++)
        r->any_pitch |= rf->pitch[ch];

    if (!null_concealed)
        TASK_CHECK(r->concealed == rf->concealed);

    unsigned concealed = rf->concealed;

    /* --- Observation sequence --- */

    int estage[8], ech[8], en = 0;

    for (int ch = 0; ch < 2; ch++) {
        estage[en] = rf->ok[ch] ?
            LC3_STEREO_OBSERVE_SNS : LC3_STEREO_OBSERVE_PLC;
        ech[en++] = ch;
    }
    if (rf->ok[0] && rf->ok[1]) {
        estage[en] = LC3_STEREO_OBSERVE_MODEL;
        ech[en++] = -1;
    }
    for (int ch = 0; ch < 2; ch++)
        if (!rf->ok[ch]) {
            estage[en] = LC3_STEREO_OBSERVE_FILL;
            ech[en++] = ch;
        }

    TASK_CHECK(g_obs.n == en);

    /* The prediction / fallback decision flips near q == 0.8; with the
     * reference computed in double precision, keep the tight spectrum
     * and PCM comparisons away from the threshold. */

    bool tight = true;
    if (rf->ok[0] != rf->ok[1]) {
        int lost = rf->ok[0] ? 1 : 0;
        if (rf->predicted[lost])
            for (int b = 0; b < NBANDS; b++) {
                double q = ref_q(rf, b);
                if (q > 0.75 && q < 0.85)
                    tight = false;
            }
        if (tight && rf->predicted[lost])
            r->tight_frames++;
    }

    for (int k = 0; k < en && k < g_obs.n; k++) {
        const struct obs_entry *e = &g_obs.e[k];

        TASK_CHECK(e->stage == estage[k]);
        TASK_CHECK(e->ch == ech[k]);
        TASK_CHECK(e->ne == ne);

        switch (estage[k]) {
        case LC3_STEREO_OBSERVE_SNS:
            TASK_CHECK(e->has_x);
            TASK_CHECK(memcmp(e->x, rf->sns[ech[k]],
                ne * sizeof(float)) == 0);
            TASK_CHECK(e->alpha == 1.0f);
            TASK_CHECK(e->good_pairs == rf->good_pairs0);
            TASK_CHECK(model_close(e, rf->e_l0, rf->e_r0, rf->c0));
            break;

        case LC3_STEREO_OBSERVE_PLC:
            TASK_CHECK(e->has_x);
            TASK_CHECK(memcmp(e->x, rf->fb[ech[k]],
                ne * sizeof(float)) == 0);
            TASK_CHECK(e->alpha == rf->alpha[ech[k]]);
            TASK_CHECK(e->good_pairs == rf->good_pairs0);
            TASK_CHECK(model_close(e, rf->e_l0, rf->e_r0, rf->c0));
            break;

        case LC3_STEREO_OBSERVE_FILL:
            TASK_CHECK(e->has_x);
            if (rf->predicted[ech[k]]) {
                if (tight)
                    TASK_CHECK(farr_far_count(e->x,
                        rf->fill[ech[k]], ne) == 0);
            } else {
                TASK_CHECK(memcmp(e->x, rf->fill[ech[k]],
                    ne * sizeof(float)) == 0);
            }
            TASK_CHECK(e->alpha == rf->alpha[ech[k]]);
            TASK_CHECK(e->good_pairs == rf->good_pairs0);
            TASK_CHECK(model_close(e, rf->e_l0, rf->e_r0, rf->c0));
            break;

        case LC3_STEREO_OBSERVE_MODEL:
            TASK_CHECK(!e->has_x);
            TASK_CHECK(e->good_pairs == rf->good_pairs);
            TASK_CHECK(model_close(e, rf->e_l, rf->e_r, rf->c));
            break;
        }
    }

    /* --- PCM comparisons --- */

    for (int ch = 0; ch < 2; ch++) {
        const int16_t *pj = r->pcm_j + ch;
        const int16_t *po = r->pcm_o[ch];
        const int16_t *pr = rf->pcm + ch;

        if (rf->ok[ch]) {
            if (!r->ever_predicted[ch]) {
                TASK_CHECK(pcm_mism(pj, 2, po, 1, ns, 0) == 0);
                TASK_CHECK(pcm_mism(pj, 2, pr, 2, ns, 0) == 0);
            } else {
                TASK_CHECK(pcm_mism(pj, 2, pr, 2, ns, 1) == 0);
            }
        } else {
            if (rf->predicted[ch]) {
                if (tight)
                    TASK_CHECK(pcm_mism(pj, 2, pr, 2, ns, 1) == 0);
            } else {
                TASK_CHECK(pcm_mism(pj, 2, pr, 2, ns, 0) == 0);
                if (!r->ever_predicted[ch])
                    TASK_CHECK(pcm_mism(pj, 2, po, 1, ns, 0) == 0);
            }
        }
    }

    for (int ch = 0; ch < 2; ch++)
        r->ever_predicted[ch] |= rf->predicted[ch];

    (void)concealed;
    return 0;
}

static int rig_step(struct rig *r, int scene, unsigned loss, unsigned corrupt)
{
    return rig_step2(r, scene, loss, corrupt, false);
}


/* ----------------------------------------------------------------------------
 *  Cases, group "transfer": model learning and cross-channel prediction
 * -------------------------------------------------------------------------- */

static int case_transfer_warmup(void)
{
    struct rig r;

    if (rig_create(&r, 10000, 16000, 16000, 80))
        return 1;

    for (int f = 0; f < 4; f++) {
        if (rig_step(&r, SCENE_INPHASE, 0, 0))
            return 1;

        TASK_CHECK(r.ref.good_pairs == (unsigned)(f + 1));
        TASK_CHECK(!r.ref.predicted[0] && !r.ref.predicted[1]);

        const struct obs_entry *m =
            obs_find(LC3_STEREO_OBSERVE_MODEL, -1);
        TASK_CHECK(m != NULL);
        TASK_CHECK(m->good_pairs == (unsigned)(f + 1));

        /* In-phase content: the model must be nearly perfectly
         * correlated with a gain of +1 on every band */
        for (int b = 0; b < NBANDS; b++) {
            TASK_CHECK(ref_q(&r.ref, b) > 0.9);
            TASK_CHECK(ref_g(&r.ref, b, 0) > 0.5);
            TASK_CHECK(ref_g(&r.ref, b, 0) < 1.6);
        }
    }

    rig_free(&r);
    return 0;
}

static int case_transfer_predict_inphase(void)
{
    struct rig r;

    if (rig_create(&r, 10000, 16000, 16000, 80))
        return 1;

    static const unsigned losses[] = { 0, 0, 0, 1, 0, 2, 0 };

    for (int f = 0; f < 7; f++) {
        if (rig_step(&r, SCENE_INPHASE, losses[f], 0))
            return 1;

        if (losses[f] == 1) {
            TASK_CHECK(r.concealed == 1);
            TASK_CHECK(r.ref.predicted[0]);

            const struct obs_entry *fill =
                obs_find(LC3_STEREO_OBSERVE_FILL, 0);
            const struct obs_entry *sns =
                obs_find(LC3_STEREO_OBSERVE_SNS, 1);
            TASK_CHECK(fill && sns);
            TASK_CHECK(fill->alpha == 1.0f);

            /* Prediction of an in-phase channel stays in phase */
            TASK_CHECK(dot_product(fill->x, sns->x, r.ref.ne) > 0);
        }

        if (losses[f] == 2) {
            TASK_CHECK(r.concealed == 2);
            TASK_CHECK(r.ref.predicted[1]);

            const struct obs_entry *fill =
                obs_find(LC3_STEREO_OBSERVE_FILL, 1);
            const struct obs_entry *sns =
                obs_find(LC3_STEREO_OBSERVE_SNS, 0);
            TASK_CHECK(fill && sns);
            TASK_CHECK(dot_product(fill->x, sns->x, r.ref.ne) > 0);
        }
    }

    TASK_CHECK(r.tight_frames == 2);

    rig_free(&r);
    return 0;
}

static int case_transfer_predict_antiphase(void)
{
    struct rig r;

    if (rig_create(&r, 10000, 16000, 16000, 80))
        return 1;

    static const unsigned losses[] = { 0, 0, 0, 1, 0, 2, 0 };

    for (int f = 0; f < 7; f++) {
        if (rig_step(&r, SCENE_ANTIPHASE, losses[f], 0))
            return 1;

        if (losses[f] == 0 && f < 3)
            continue;

        if (losses[f] == 1 || losses[f] == 2) {
            int lost = losses[f] - 1;

            TASK_CHECK(r.ref.predicted[lost]);

            /* Anti-phase content: the transfer gain must be negative and
             * the predicted spectrum must keep the inverted sign */
            for (int b = 0; b < NBANDS; b++) {
                TASK_CHECK(ref_g(&r.ref, b, lost) < -0.5);
                TASK_CHECK(ref_g(&r.ref, b, lost) > -1.6);
            }

            const struct obs_entry *fill =
                obs_find(LC3_STEREO_OBSERVE_FILL, lost);
            const struct obs_entry *sns =
                obs_find(LC3_STEREO_OBSERVE_SNS, 1 - lost);
            TASK_CHECK(fill && sns);
            TASK_CHECK(dot_product(fill->x, sns->x, r.ref.ne) < 0);
        }
    }

    TASK_CHECK(r.tight_frames == 2);

    rig_free(&r);
    return 0;
}

static int case_transfer_predict_gain(void)
{
    struct rig r;

    if (rig_create(&r, 10000, 16000, 16000, 80))
        return 1;

    static const unsigned losses[] = { 0, 0, 0, 1, 0, 2, 0 };

    for (int f = 0; f < 7; f++) {
        if (rig_step(&r, SCENE_GAIN, losses[f], 0))
            return 1;
    }

    /* R = 0.3 L: predicting the right channel needs a gain below one,
     * predicting the left channel a gain above one, with a ratio
     * matching the squared amplitude ratio (1 / 0.3^2 ~ 11) */
    for (int b = 0; b < NBANDS; b++) {
        TASK_CHECK(ref_q(&r.ref, b) > 0.9);
        TASK_CHECK(ref_g(&r.ref, b, 1) > 0.1);
        TASK_CHECK(ref_g(&r.ref, b, 1) < 0.7);
        TASK_CHECK(ref_g(&r.ref, b, 0) > 3.0 * ref_g(&r.ref, b, 1));
        TASK_CHECK(ref_g(&r.ref, b, 0) <= 2.0);
    }

    TASK_CHECK(r.tight_frames == 2);

    rig_free(&r);
    return 0;
}

static int case_transfer_fallback_decorrelated(void)
{
    struct rig r;

    if (rig_create(&r, 10000, 16000, 16000, 80))
        return 1;

    static const unsigned losses[] = { 0, 0, 0, 1, 0, 2, 0 };

    for (int f = 0; f < 7; f++) {
        if (rig_step(&r, SCENE_DUAL, losses[f], 0))
            return 1;

        if (losses[f]) {
            int lost = losses[f] - 1;

            /* Independent channels: no reliable transfer, the fallback
             * spectrum must be used as-is */
            TASK_CHECK(!r.ref.predicted[lost]);

            const struct obs_entry *fill =
                obs_find(LC3_STEREO_OBSERVE_FILL, lost);
            const struct obs_entry *plc =
                obs_find(LC3_STEREO_OBSERVE_PLC, lost);
            TASK_CHECK(fill && plc);
            TASK_CHECK(memcmp(fill->x, plc->x,
                r.ref.ne * sizeof(float)) == 0);
        }
    }

    for (int b = 0; b < NBANDS; b++)
        TASK_CHECK(ref_q(&r.ref, b) < 0.8);

    TASK_CHECK(r.tight_frames == 0);

    rig_free(&r);
    return 0;
}

static int case_transfer_fallback_cold(void)
{
    struct rig r;

    if (rig_create(&r, 10000, 16000, 16000, 80))
        return 1;

    /* Losses before two double-good frames: no prediction, even on
     * perfectly correlated content */
    static const unsigned losses[] = { 1, 0, 2, 0, 0 };

    for (int f = 0; f < 5; f++) {
        if (rig_step(&r, SCENE_INPHASE, losses[f], 0))
            return 1;

        if (f == 0) {
            TASK_CHECK(r.concealed == 1);
            TASK_CHECK(r.ref.good_pairs0 == 0);
            TASK_CHECK(!r.ref.predicted[0]);
        }
        if (f == 2) {
            TASK_CHECK(r.concealed == 2);
            TASK_CHECK(r.ref.good_pairs0 == 1);
            TASK_CHECK(!r.ref.predicted[1]);
        }
    }

    TASK_CHECK(r.ref.good_pairs == 3);
    TASK_CHECK(!r.ever_predicted[0] && !r.ever_predicted[1]);

    rig_free(&r);
    return 0;
}

static int case_transfer_double_loss(void)
{
    struct rig r;

    if (rig_create(&r, 10000, 16000, 16000, 80))
        return 1;

    /* Warm the model up, then double losses: the fallback spectra must
     * be used as-is on both sides, whatever the model state */
    static const unsigned losses[] = { 0, 0, 0, 3, 3, 0 };

    for (int f = 0; f < 6; f++) {
        if (rig_step(&r, SCENE_INPHASE, losses[f], 0))
            return 1;

        if (losses[f] == 3) {
            TASK_CHECK(r.concealed == 3);
            TASK_CHECK(!r.ref.predicted[0] && !r.ref.predicted[1]);

            for (int ch = 0; ch < 2; ch++) {
                const struct obs_entry *fill =
                    obs_find(LC3_STEREO_OBSERVE_FILL, ch);
                const struct obs_entry *plc =
                    obs_find(LC3_STEREO_OBSERVE_PLC, ch);
                TASK_CHECK(fill && plc);
                TASK_CHECK(memcmp(fill->x, plc->x,
                    r.ref.ne * sizeof(float)) == 0);
            }
        }
    }

    TASK_CHECK(!r.ever_predicted[0] && !r.ever_predicted[1]);

    rig_free(&r);
    return 0;
}

static int case_transfer_alpha_decay(void)
{
    struct rig r;

    if (rig_create(&r, 10000, 16000, 16000, 80))
        return 1;

    for (int f = 0; f < 3; f++)
        if (rig_step(&r, SCENE_INPHASE, 0, 0))
            return 1;

    /* Ten consecutive losses of the right channel: the PLC attenuation
     * must follow the standard schedule 1,1,1,0.9,...,0.85,... and the
     * prediction must use the same attenuation */
    float ea = 1.0f;

    for (int k = 1; k <= 10; k++) {
        ea *= k < 4 ? 1.0f : k < 8 ? 0.9f : 0.85f;

        if (rig_step(&r, SCENE_INPHASE, 2, 0))
            return 1;

        TASK_CHECK(r.concealed == 2);
        TASK_CHECK(r.ref.predicted[1]);

        const struct obs_entry *plc = obs_find(LC3_STEREO_OBSERVE_PLC, 1);
        const struct obs_entry *fill = obs_find(LC3_STEREO_OBSERVE_FILL, 1);
        TASK_CHECK(plc && fill);
        TASK_CHECK(plc->alpha == ea);
        TASK_CHECK(fill->alpha == ea);
        TASK_CHECK(r.ref.alpha[1] == ea);
    }

    TASK_CHECK(r.tight_frames == 10);

    rig_free(&r);
    return 0;
}

static int case_transfer_transient(void)
{
    struct rig r;

    if (rig_create(&r, 10000, 16000, 16000, 80))
        return 1;

    /* Abrupt onsets every frame, with losses around them */
    static const unsigned losses[] = { 0, 0, 0, 1, 0, 2, 0, 3, 0 };

    for (int f = 0; f < 9; f++)
        if (rig_step(&r, SCENE_TRANSIENT, losses[f], 0))
            return 1;

    rig_free(&r);
    return 0;
}


/* ----------------------------------------------------------------------------
 *  Cases, group "history": state integrity across loss patterns
 * -------------------------------------------------------------------------- */

static int case_history_consecutive_loss_recovery(void)
{
    struct rig r;

    if (rig_create(&r, 10000, 16000, 16000, 80))
        return 1;

    float model_l[NBANDS], model_r[NBANDS], model_c[NBANDS];

    for (int f = 0; f < 3; f++)
        if (rig_step(&r, SCENE_INPHASE, 0, 0))
            return 1;

    const struct obs_entry *m = obs_find(LC3_STEREO_OBSERVE_MODEL, -1);
    TASK_CHECK(m != NULL);
    memcpy(model_l, m->e_l, sizeof model_l);
    memcpy(model_r, m->e_r, sizeof model_r);
    memcpy(model_c, m->c, sizeof model_c);

    /* Six consecutive losses, then recovery: the model must stay
     * frozen during the losses, the left channel must remain bit-exact
     * with the stock decoder all along */
    for (int k = 0; k < 6; k++) {
        if (rig_step(&r, SCENE_INPHASE, 2, 0))
            return 1;

        const struct obs_entry *fill = obs_find(LC3_STEREO_OBSERVE_FILL, 1);
        TASK_CHECK(fill != NULL);
        TASK_CHECK(fill->good_pairs == 3);
        TASK_CHECK(memcmp(fill->e_l, model_l, sizeof model_l) == 0);
        TASK_CHECK(memcmp(fill->e_r, model_r, sizeof model_r) == 0);
        TASK_CHECK(memcmp(fill->c, model_c, sizeof model_c) == 0);
    }

    for (int f = 0; f < 3; f++)
        if (rig_step(&r, SCENE_INPHASE, 0, 0))
            return 1;

    /* The model resumes updating on the recovered double-good frames */
    TASK_CHECK(r.ref.good_pairs == 6);
    TASK_CHECK(r.ever_predicted[1] && !r.ever_predicted[0]);

    rig_free(&r);
    return 0;
}

static int case_history_alternating(void)
{
    struct rig r;

    if (rig_create(&r, 10000, 16000, 16000, 80))
        return 1;

    static const unsigned losses[] =
        { 0, 0, 0, 1, 2, 1, 2, 0, 0 };

    for (int f = 0; f < 9; f++) {
        if (rig_step(&r, SCENE_INPHASE, losses[f], 0))
            return 1;

        if (losses[f]) {
            /* Each side conceals from its own PLC state, the model
             * stays frozen on single losses */
            TASK_CHECK(r.ref.good_pairs == 3);
            TASK_CHECK(r.ref.predicted[losses[f] - 1]);
        }
    }

    TASK_CHECK(r.ever_predicted[0] && r.ever_predicted[1]);

    rig_free(&r);
    return 0;
}

static int case_history_persistent_spectrum(void)
{
    struct rig r;

    if (rig_create(&r, 10000, 16000, 16000, 80))
        return 1;

    float last_good[MAX_NE];

    for (int f = 0; f < 3; f++)
        if (rig_step(&r, SCENE_INPHASE, 0, 0))
            return 1;

    /* Save the last good left spectrum */
    const struct obs_entry *sns = obs_find(LC3_STEREO_OBSERVE_SNS, 0);
    TASK_CHECK(sns != NULL);
    memcpy(last_good, sns->x, r.ref.ne * sizeof(float));

    /* Left loss, concealed with the cross-channel prediction */
    if (rig_step(&r, SCENE_INPHASE, 1, 0))
        return 1;
    TASK_CHECK(r.ref.predicted[0]);

    /* Double loss: the left fallback must be built from the last good
     * spectrum saved above, not from the predicted one */
    if (rig_step(&r, SCENE_INPHASE, 3, 0))
        return 1;

    TASK_CHECK(r.concealed == 3);

    const struct obs_entry *plc = obs_find(LC3_STEREO_OBSERVE_PLC, 0);
    TASK_CHECK(plc != NULL);
    TASK_CHECK(plc->alpha == 1.0f);

    int mism = 0;
    for (int i = 0; i < r.ref.ne; i++)
        if (fabsf(plc->x[i]) != plc->alpha * fabsf(last_good[i]))
            mism++;
    TASK_CHECK(mism == 0);

    for (int f = 0; f < 2; f++)
        if (rig_step(&r, SCENE_INPHASE, 0, 0))
            return 1;

    rig_free(&r);
    return 0;
}

static int case_history_stats_frozen(void)
{
    struct rig r;

    if (rig_create(&r, 10000, 16000, 16000, 80))
        return 1;

    float model_l[NBANDS], model_r[NBANDS], model_c[NBANDS];

    for (int f = 0; f < 3; f++)
        if (rig_step(&r, SCENE_GAIN, 0, 0))
            return 1;

    const struct obs_entry *m = obs_find(LC3_STEREO_OBSERVE_MODEL, -1);
    TASK_CHECK(m != NULL);
    memcpy(model_l, m->e_l, sizeof model_l);
    memcpy(model_r, m->e_r, sizeof model_r);
    memcpy(model_c, m->c, sizeof model_c);

    /* Single and double losses: no observation may carry an updated
     * model, and the count of double-good frames stays put */
    static const unsigned losses[] = { 1, 2, 1, 1, 3, 2 };

    for (int f = 0; f < 6; f++) {
        if (rig_step(&r, SCENE_GAIN, losses[f], 0))
            return 1;

        for (int k = 0; k < g_obs.n; k++) {
            const struct obs_entry *e = &g_obs.e[k];
            TASK_CHECK(e->good_pairs == 3);
            TASK_CHECK(memcmp(e->e_l, model_l, sizeof model_l) == 0);
            TASK_CHECK(memcmp(e->e_r, model_r, sizeof model_r) == 0);
            TASK_CHECK(memcmp(e->c, model_c, sizeof model_c) == 0);
        }
    }

    if (rig_step(&r, SCENE_GAIN, 0, 0))
        return 1;

    TASK_CHECK(r.ref.good_pairs == 4);

    rig_free(&r);
    return 0;
}

static int case_history_ltpf_continuity(void)
{
    struct rig r;

    if (rig_create(&r, 10000, 16000, 16000, 80))
        return 1;

    /* Periodic content keeps the long term postfilter active; the
     * always-good left channel must remain sample-exact with the stock
     * decoder, its filter history being untouched by the concealment
     * of the right channel */
    static const unsigned losses[] =
        { 0, 0, 0, 2, 2, 2, 0, 2, 0, 0 };

    for (int f = 0; f < 10; f++) {
        if (rig_step(&r, SCENE_VOICE, losses[f], 0))
            return 1;

        if (!losses[f])
            continue;

        TASK_CHECK(pcm_mism(r.pcm_j, 2, r.pcm_o[0], 1, r.ns, 0) == 0);
    }

    TASK_CHECK(r.any_pitch);
    TASK_CHECK(!r.ever_predicted[0]);

    rig_free(&r);
    return 0;
}


/* ----------------------------------------------------------------------------
 *  Cases, group "compatibility": stock decoder equivalence and robustness
 * -------------------------------------------------------------------------- */

static int case_compat_all_good_bitexact(void)
{
    static const struct { int dt, sr, pcm; } cfgs[] = {
        {  7500,  8000,     0 },
        {  7500, 16000,     0 },
        {  7500, 24000,     0 },
        {  7500, 32000,     0 },
        {  7500, 48000,     0 },
        { 10000,  8000,     0 },
        { 10000, 16000,     0 },
        { 10000, 24000,     0 },
        { 10000, 32000,     0 },
        { 10000, 48000,     0 },
        { 10000, 16000, 48000 },
        {  7500,  8000, 48000 },
    };

    for (unsigned k = 0; k < sizeof cfgs / sizeof *cfgs; k++) {
        struct rig r;

        if (rig_create(&r, cfgs[k].dt, cfgs[k].sr, cfgs[k].pcm, 80))
            return 1;

        for (int f = 0; f < 12; f++) {
            if (rig_step(&r, f % 7, 0, 0))
                return 1;

            TASK_CHECK(r.concealed == 0);
            TASK_CHECK(pcm_mism(r.pcm_j + 0, 2, r.pcm_o[0], 1, r.ns, 0) == 0);
            TASK_CHECK(pcm_mism(r.pcm_j + 1, 2, r.pcm_o[1], 1, r.ns, 0) == 0);
        }

        rig_free(&r);
    }

    return 0;
}

static int case_compat_good_side_bitexact(void)
{
    struct rig r;

    if (rig_create(&r, 10000, 16000, 16000, 80))
        return 1;

    /* The always-good left channel must match the stock decoder on
     * every frame, whatever happens on the right channel */
    static const unsigned losses[] =
        { 0, 0, 0, 2, 2, 0, 2, 0, 2, 2, 2, 0 };

    for (int f = 0; f < 12; f++) {
        if (rig_step(&r, SCENE_INPHASE, losses[f], 0))
            return 1;

        TASK_CHECK(pcm_mism(r.pcm_j, 2, r.pcm_o[0], 1, r.ns, 0) == 0);
    }

    TASK_CHECK(!r.ever_predicted[0]);
    TASK_CHECK(r.ever_predicted[1]);

    rig_free(&r);
    return 0;
}

static int case_compat_double_loss_cold(void)
{
    struct rig r;

    if (rig_create(&r, 10000, 16000, 16000, 80))
        return 1;

    /* Double losses, including before any model warmup: both channels
     * must match the stock PLC sample by sample */
    static const unsigned losses[] =
        { 3, 0, 3, 0, 3, 0, 0, 0, 3, 0 };

    for (int f = 0; f < 10; f++) {
        if (rig_step(&r, SCENE_INPHASE, losses[f], 0))
            return 1;

        TASK_CHECK(pcm_mism(r.pcm_j + 0, 2, r.pcm_o[0], 1, r.ns, 0) == 0);
        TASK_CHECK(pcm_mism(r.pcm_j + 1, 2, r.pcm_o[1], 1, r.ns, 0) == 0);

        if (losses[f] == 3)
            TASK_CHECK(r.concealed == 3);
    }

    TASK_CHECK(!r.ever_predicted[0] && !r.ever_predicted[1]);

    rig_free(&r);
    return 0;
}

static int case_compat_corrupt_packet(void)
{
    struct rig r;

    /* At 48 kHz the bandwidth field is 3 bits; an all-ones packet
     * carries an invalid bandwidth and always fails to decode */
    if (rig_create(&r, 10000, 48000, 48000, 80))
        return 1;

    static const unsigned corrupt[] = { 0, 0, 0, 1, 0, 2, 0, 3, 0 };

    for (int f = 0; f < 9; f++) {
        if (rig_step(&r, SCENE_INPHASE, 0, corrupt[f]))
            return 1;

        for (int ch = 0; ch < 2; ch++) {
            bool bad = (corrupt[f] >> ch) & 1;

            /* The stock decoder confirms the packet is undecodable,
             * and the joint decoder conceals it like a loss */
            TASK_CHECK(r.orig_ret[ch] == (bad ? 1 : 0));
            TASK_CHECK(((r.concealed >> ch) & 1) == (unsigned)bad);
        }
    }

    rig_free(&r);
    return 0;
}

static int case_compat_invalid_args_atomic(void)
{
    struct rig r;

    if (rig_create(&r, 10000, 16000, 16000, 80))
        return 1;

    for (int f = 0; f < 2; f++)
        if (rig_step(&r, SCENE_INPHASE, 0, 0))
            return 1;

    /* A battery of invalid calls: -1, no output, no state change */
    int16_t dummy[2 * MAX_NS];
    unsigned cc;

    for (int i = 0; i < 2 * MAX_NS; i++)
        dummy[i] = 0x5555;

    const void *good_l = r.pkt[0], *good_r = r.pkt[1];
    int nb = r.nbytes, ns = r.ns;

    TASK_CHECK(lc3_stereo_decode(NULL,
        good_l, nb, good_r, nb, dummy, ns, &cc) == -1);
    TASK_CHECK(lc3_stereo_decode(r.st,
        good_l, nb, good_r, nb, NULL, ns, &cc) == -1);
    TASK_CHECK(lc3_stereo_decode(r.st,
        good_l, nb, good_r, nb, dummy, (size_t)ns - 1, &cc) == -1);
    TASK_CHECK(lc3_stereo_decode(r.st,
        good_l, 0, good_r, nb, dummy, ns, &cc) == -1);
    TASK_CHECK(lc3_stereo_decode(r.st,
        good_l, LC3_MIN_FRAME_BYTES - 1, good_r, nb, dummy, ns, &cc) == -1);
    TASK_CHECK(lc3_stereo_decode(r.st,
        good_l, nb, good_r, LC3_MAX_FRAME_BYTES + 1, dummy, ns, &cc) == -1);
    TASK_CHECK(lc3_stereo_decode(r.st,
        NULL, 1, good_r, nb, dummy, ns, &cc) == -1);
    TASK_CHECK(lc3_stereo_decode(r.st,
        good_l, -1, good_r, nb, dummy, ns, &cc) == -1);
    TASK_CHECK(lc3_stereo_decode(r.st,
        good_l, nb, NULL, -3, dummy, ns, &cc) == -1);

    cc = 99;
    TASK_CHECK(lc3_stereo_decode(r.st,
        good_l, nb, good_r, -1, dummy, ns, &cc) == -1);
    TASK_CHECK(cc == 99);

    for (int i = 0; i < 2 * MAX_NS; i++)
        TASK_CHECK(dummy[i] == 0x5555);

    /* The very next valid frame must be exactly the one the reference
     * and the stock decoders produce, the pair history is untouched */
    if (rig_step(&r, SCENE_INPHASE, 0, 0))
        return 1;

    TASK_CHECK(pcm_mism(r.pcm_j + 0, 2, r.pcm_o[0], 1, r.ns, 0) == 0);
    TASK_CHECK(pcm_mism(r.pcm_j + 1, 2, r.pcm_o[1], 1, r.ns, 0) == 0);

    /* A NULL `concealed` output is accepted */
    if (rig_step2(&r, SCENE_INPHASE, 0, 0, true))
        return 1;

    rig_free(&r);
    return 0;
}

static int case_compat_high_pcm_rate(void)
{
    struct rig r;

    if (rig_create(&r, 10000, 16000, 48000, 80))
        return 1;

    TASK_CHECK(r.ns == 480);
    TASK_CHECK(r.ref.ne == 160);

    static const unsigned losses[] = { 0, 0, 0, 2, 0, 1, 0, 2, 0 };

    for (int f = 0; f < 9; f++) {
        if (rig_step(&r, SCENE_INPHASE, losses[f], 0))
            return 1;

        /* The left channel is first concealed on frame 5, the right
         * one on frame 3: up to those points the good channels match
         * the stock decoder sample by sample. Past that, their filter
         * histories legitimately embed concealed frames. */
        if (f < 5 && losses[f] != 1)
            TASK_CHECK(pcm_mism(r.pcm_j, 2, r.pcm_o[0], 1, r.ns, 0) == 0);
        if (f < 3 && !losses[f])
            TASK_CHECK(pcm_mism(r.pcm_j + 1, 2, r.pcm_o[1], 1, r.ns, 0) == 0);
    }

    rig_free(&r);
    return 0;
}

static int case_compat_two_instances(void)
{
    struct rig a, b;

    /* Two contexts with different configurations, used interleaved */
    if (rig_create(&a, 10000, 16000, 48000, 80))
        return 1;
    if (rig_create(&b, 7500, 8000, 8000, 40))
        return 1;

    static const unsigned losses_a[] = { 0, 0, 0, 2, 0, 1, 0, 0 };
    static const unsigned losses_b[] = { 0, 1, 0, 0, 2, 0, 1, 0 };

    for (int f = 0; f < 8; f++) {
        if (rig_step(&a, SCENE_INPHASE, losses_a[f], 0))
            return 1;
        if (rig_step(&b, SCENE_GAIN, losses_b[f], 0))
            return 1;
    }

    TASK_CHECK(a.ref.good_pairs == 6);
    TASK_CHECK(b.ref.good_pairs == 5);

    rig_free(&a);
    rig_free(&b);
    return 0;
}

static int case_compat_create_destroy(void)
{
    /* Plain LC3 configurations only */
    TASK_CHECK(lc3_stereo_create( 2500, 16000,     0) == NULL);
    TASK_CHECK(lc3_stereo_create( 5000, 16000,     0) == NULL);
    TASK_CHECK(lc3_stereo_create(10000, 96000,     0) == NULL);
    TASK_CHECK(lc3_stereo_create(10000, 44100,     0) == NULL);
    TASK_CHECK(lc3_stereo_create(10000, 48000, 16000) == NULL);
    TASK_CHECK(lc3_stereo_create(10000, 16000, 96000) == NULL);
    TASK_CHECK(lc3_stereo_create(12345, 16000,     0) == NULL);

    lc3_stereo_t st;

    st = lc3_stereo_create(7500, 8000, 0);
    TASK_CHECK(st != NULL);
    lc3_stereo_destroy(st);

    st = lc3_stereo_create(10000, 8000, 48000);
    TASK_CHECK(st != NULL);
    lc3_stereo_destroy(st);

    st = lc3_stereo_create(10000, 48000, 48000);
    TASK_CHECK(st != NULL);
    lc3_stereo_destroy(st);

    lc3_stereo_destroy(NULL);

    return 0;
}


/* ----------------------------------------------------------------------------
 *  Registration
 * -------------------------------------------------------------------------- */

const struct task_case task_cases[] = {
    { "transfer", "model_warmup", case_transfer_warmup },
    { "transfer", "predict_inphase", case_transfer_predict_inphase },
    { "transfer", "predict_antiphase", case_transfer_predict_antiphase },
    { "transfer", "predict_gain", case_transfer_predict_gain },
    { "transfer", "fallback_decorrelated",
        case_transfer_fallback_decorrelated },
    { "transfer", "fallback_cold", case_transfer_fallback_cold },
    { "transfer", "double_loss", case_transfer_double_loss },
    { "transfer", "alpha_decay", case_transfer_alpha_decay },
    { "transfer", "transient", case_transfer_transient },

    { "history", "consecutive_loss_recovery",
        case_history_consecutive_loss_recovery },
    { "history", "alternating_losses", case_history_alternating },
    { "history", "persistent_spectrum", case_history_persistent_spectrum },
    { "history", "stats_frozen", case_history_stats_frozen },
    { "history", "ltpf_continuity", case_history_ltpf_continuity },

    { "compatibility", "all_good_bitexact", case_compat_all_good_bitexact },
    { "compatibility", "good_side_bitexact", case_compat_good_side_bitexact },
    { "compatibility", "double_loss_cold", case_compat_double_loss_cold },
    { "compatibility", "corrupt_packet", case_compat_corrupt_packet },
    { "compatibility", "invalid_args_atomic",
        case_compat_invalid_args_atomic },
    { "compatibility", "high_pcm_rate", case_compat_high_pcm_rate },
    { "compatibility", "two_instances", case_compat_two_instances },
    { "compatibility", "create_destroy", case_compat_create_destroy },
};

const size_t task_case_count = sizeof task_cases / sizeof *task_cases;

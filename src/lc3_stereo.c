/******************************************************************************
 *
 *  Copyright 2022 Google LLC
 *
 *  Licensed under the Apache License, Version 2.0 (the "License");
 *  you may not use this file except in compliance with the License.
 *  You may obtain a copy of the License at:
 *
 *  http://www.apache.org/licenses/LICENSE-2.0
 *
 *  Unless required by applicable law or agreed to in writing, software
 *  distributed under the License is distributed on an "AS IS" BASIS,
 *  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *  See the License for the specific language governing permissions and
 *  limitations under the License.
 *
 ******************************************************************************/

/**
 * Joint stereo decoding of independently encoded LC3 channels
 *
 * This is a non-standard extension, see `lc3_stereo.h`. The decoding of
 * each channel follows the exact same pipeline as `lc3_decode()`, but the
 * two channels of a frame are brought together to the post-TNS/SNS
 * spectral domain before any packet loss concealment, so that a missing
 * spectrum can be predicted from the other channel of the same frame.
 * Each channel then goes through its own IMDCT, overlap, LTPF and output
 * history handling, exactly like the single channel decoder does.
 */

#include <lc3_stereo.h>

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

#include <stdlib.h>
#include <string.h>


/**
 * Frame side data, mirrors the decoder local layout of `lc3.c`
 */

struct side_data {
    enum lc3_bandwidth bw;
    bool pitch_present;
    lc3_ltpf_data_t ltpf;
    lc3_sns_data_t sns;
    lc3_tns_data_t tns;
    lc3_spec_side_t spec;
};


/**
 * Stereo decoder context
 *
 * dec             The two single channel decoder states
 * ns              PCM samples per frame and channel, at the output rate
 * ne              Spectral coefficients per frame, at the bitstream rate
 * e_l, e_r, c     Cross-channel transfer model, per band means of
 *                 L^2, R^2 and L*R of the post-SNS spectra
 * good_pairs      Count of double-good frames seen so far
 */

#define LC3_STEREO_BANDS 8

struct lc3_stereo {
    struct lc3_decoder *dec[2];

    int ns, ne;

    float e_l[LC3_STEREO_BANDS];
    float e_r[LC3_STEREO_BANDS];
    float c[LC3_STEREO_BANDS];
    unsigned good_pairs;
};


/**
 * Read-only observation point, weak no-op by default
 */

__attribute__((weak))
LC3_EXPORT void lc3_stereo_observe(
    const struct lc3_stereo_observation *obs)
{
    (void)obs;
}

/**
 * Report an observation point
 */
static void observe(const struct lc3_stereo *ctx,
    int stage, int channel, const float *x)
{
    const struct lc3_stereo_observation obs = {
        .stage = stage, .channel = channel,
        .x = x, .ne = ctx->ne,
        .alpha = channel >= 0 ? ctx->dec[channel]->plc.alpha : 1.0f,
        .good_pairs = ctx->good_pairs,
        .e_l = ctx->e_l, .e_r = ctx->e_r, .c = ctx->c,
    };

    lc3_stereo_observe(&obs);
}


/* ----------------------------------------------------------------------------
 *  Context management
 * -------------------------------------------------------------------------- */

/**
 * Create a joint stereo decoder context
 */
LC3_EXPORT lc3_stereo_t lc3_stereo_create(
    int dt_us, int sr_hz, int sr_pcm_hz)
{
    /* --- Check parameters --- *
     * Limited to the plain LC3 configurations, the PCM output rate
     * follows the bitstream rate when set to 0, or upsamples it. */

    if (dt_us != 7500 && dt_us != 10000)
        return NULL;

    if (!LC3_CHECK_SR_HZ(sr_hz))
        return NULL;

    if (sr_pcm_hz == 0)
        sr_pcm_hz = sr_hz;

    if (!LC3_CHECK_SR_HZ(sr_pcm_hz) || sr_pcm_hz < sr_hz)
        return NULL;

    unsigned dec_size = lc3_decoder_size(dt_us, sr_pcm_hz);
    if (!dec_size)
        return NULL;

    /* --- Setup context --- */

    lc3_stereo_t ctx = calloc(1, sizeof(*ctx));
    if (!ctx)
        return NULL;

    for (int ch = 0; ch < 2; ch++) {
        void *mem = malloc(dec_size);

        ctx->dec[ch] = mem ? lc3_setup_decoder(
            dt_us, sr_hz, sr_pcm_hz, mem) : NULL;

        if (!ctx->dec[ch]) {
            free(mem);
            lc3_stereo_destroy(ctx);
            return NULL;
        }
    }

    ctx->ns = lc3_frame_samples(dt_us, sr_pcm_hz);
    ctx->ne = lc3_ne(ctx->dec[0]->dt, ctx->dec[0]->sr);

    return ctx;
}

/**
 * Destroy a joint stereo decoder context
 */
LC3_EXPORT void lc3_stereo_destroy(lc3_stereo_t ctx)
{
    if (!ctx)
        return;

    /* The decoder handles point at their memory space */
    free(ctx->dec[0]);
    free(ctx->dec[1]);
    free(ctx);
}


/* ----------------------------------------------------------------------------
 *  Decoding
 * -------------------------------------------------------------------------- */

/**
 * Decode bitstream, mirrors `decode()` of `lc3.c`
 * decoder         Decoder state
 * data, nbytes    Input bitstream buffer
 * side            Return the side data
 * return          0: Ok  < 0: Bitsream error detected
 */
static int frame_decode(struct lc3_decoder *decoder,
    const void *data, int nbytes, struct side_data *side)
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

/**
 * Update the transfer model on a double-good frame
 * ctx             Decoder context
 * xl, xr          Post-SNS spectra of both channels
 */
static void model_update(lc3_stereo_t ctx, const float *xl, const float *xr)
{
    int ne = ctx->ne;

    for (int b = 0; b < LC3_STEREO_BANDS; b++) {
        int i0 = (b * ne) / LC3_STEREO_BANDS;
        int i1 = ((b + 1) * ne) / LC3_STEREO_BANDS;

        float sl = 0, sr = 0, slr = 0;
        for (int i = i0; i < i1; i++) {
            float l = xl[i], r = xr[i];
            sl += l * l; sr += r * r; slr += l * r;
        }

        int n = i1 - i0;
        float ml = sl / n, mr = sr / n, mlr = slr / n;

        if (ctx->good_pairs == 0) {
            ctx->e_l[b] = ml; ctx->e_r[b] = mr; ctx->c[b] = mlr;
        } else {
            ctx->e_l[b] = 0.75f * ctx->e_l[b] + 0.25f * ml;
            ctx->e_r[b] = 0.75f * ctx->e_r[b] + 0.25f * mr;
            ctx->c[b]   = 0.75f * ctx->c[b]   + 0.25f * mlr;
        }
    }

    ctx->good_pairs++;
}

/**
 * Predict the missing channel of a single-loss frame
 * ctx             Decoder context
 * lost            Channel index of the lost side
 * f               Fallback PLC spectrum of the lost channel, updated
 * og              Post-SNS spectrum of the good channel
 */
static void model_predict(lc3_stereo_t ctx,
    int lost, float *f, const float *og)
{
    int ne = ctx->ne;
    float alpha = ctx->dec[lost]->plc.alpha;
    bool warm = ctx->good_pairs >= 2;

    for (int b = 0; b < LC3_STEREO_BANDS; b++) {
        int i0 = (b * ne) / LC3_STEREO_BANDS;
        int i1 = ((b + 1) * ne) / LC3_STEREO_BANDS;

        float q = 0, g = 0;
        bool predict = false;

        if (warm) {
            float el = ctx->e_l[b], er = ctx->e_r[b], c = ctx->c[b];

            q = LC3_CLIP(c * c / (el * er + 1e-20f), 0.0f, 1.0f);

            if (q >= 0.8f) {
                g = LC3_CLIP(c / ((lost == 0 ? er : el) + 1e-20f),
                    -2.0f, 2.0f);
                predict = true;
            }
        }

        if (predict)
            for (int i = i0; i < i1; i++)
                f[i] = (1.0f - q) * f[i] + q * alpha * g * og[i];
    }
}

/**
 * Decode a frame of the stereo pair
 */
LC3_EXPORT int lc3_stereo_decode(lc3_stereo_t ctx,
    const void *left, int left_bytes,
    const void *right, int right_bytes,
    int16_t *pcm, size_t capacity, unsigned *concealed)
{
    const void *in[2] = { left, right };
    int nbytes[2] = { left_bytes, right_bytes };

    /* --- Check parameters --- *
     * Everything is validated before any processing, so that the
     * decoder state and the output are left untouched on error. */

    if (!ctx || !pcm)
        return -1;

    enum lc3_dt dt = ctx->dec[0]->dt;
    enum lc3_srate sr = ctx->dec[0]->sr;
    enum lc3_srate sr_pcm = ctx->dec[0]->sr_pcm;

    int ns = ctx->ns, ne = ctx->ne;

    if (capacity < (size_t)ns)
        return -1;

    for (int ch = 0; ch < 2; ch++) {
        if (!in[ch]) {
            if (nbytes[ch] != 0)
                return -1;
        } else if (nbytes[ch] < LC3_MIN_FRAME_BYTES ||
                   nbytes[ch] > lc3_max_frame_bytes(dt, sr))
            return -1;
    }

    /* --- Bitstream decoding, to the spectral coefficients --- */

    struct side_data side[2];
    bool ok[2];
    float *xf[2], *xg[2];

    for (int ch = 0; ch < 2; ch++) {
        struct lc3_decoder *dec = ctx->dec[ch];

        xf[ch] = dec->x + dec->xs_off;
        xg[ch] = dec->x + dec->xg_off;

        ok[ch] = in[ch] &&
            frame_decode(dec, in[ch], nbytes[ch], &side[ch]) >= 0;
    }

    /* --- TNS / SNS synthesis of the good channels --- *
     * The lost channels get the standard PLC fallback spectrum, which
     * advances the PLC state (seed, count and attenuation) as usual.
     * The persistent last-good spectrum `xg` is left untouched. */

    for (int ch = 0; ch < 2; ch++) {
        struct lc3_decoder *dec = ctx->dec[ch];

        if (ok[ch]) {
            lc3_plc_suspend(&dec->plc);
            lc3_tns_synthesize(dt, side[ch].bw, &side[ch].tns, xf[ch]);
            lc3_sns_synthesize(dt, sr, &side[ch].sns, xf[ch], xg[ch]);
            observe(ctx, LC3_STEREO_OBSERVE_SNS, ch, xg[ch]);
        } else {
            lc3_plc_synthesize(dt, sr, &dec->plc, xg[ch], xf[ch]);
            observe(ctx, LC3_STEREO_OBSERVE_PLC, ch, xf[ch]);
        }
    }

    /* --- Cross-channel transfer model --- *
     * Updated on double-good frames only, and used only when exactly
     * one channel is lost on this frame. */

    if (ok[0] && ok[1]) {
        model_update(ctx, xg[0], xg[1]);
        observe(ctx, LC3_STEREO_OBSERVE_MODEL, -1, NULL);
    }

    if (ok[0] != ok[1]) {
        int lost = ok[0] ? 1 : 0;

        model_predict(ctx, lost, xf[lost], xg[1 - lost]);
    }

    /* --- Synthesis, per channel --- *
     * Tail zeroing, IMDCT, overlap, LTPF and ring history are handled
     * per channel, on each channel's own timing, like `lc3_decode()`. */

    for (int ch = 0; ch < 2; ch++) {
        struct lc3_decoder *dec = ctx->dec[ch];

        if (!ok[ch]) {
            memset(xf[ch] + ne, 0,
                (lc3_ns(dt, sr_pcm) - ne) * sizeof(float));
            observe(ctx, LC3_STEREO_OBSERVE_FILL, ch, xf[ch]);
        }

        float *xd = dec->x + dec->xd_off;
        float *xh = dec->x + dec->xh_off;
        float *xs = xf[ch];

        lc3_mdct_inverse(dt, sr_pcm, sr,
            ok[ch] ? xg[ch] : xf[ch], xd, xs);

        if (!lc3_hr(sr))
            lc3_ltpf_synthesize(dt, sr_pcm, in[ch] ? nbytes[ch] : 0,
                &dec->ltpf,
                ok[ch] && side[ch].pitch_present ? &side[ch].ltpf : NULL,
                xh, xs);

        int16_t *p = pcm + ch;
        for (int i = 0; i < ns; i++, p += 2) {
            float v = xs[i];
            int32_t s = v >= 0 ? (int)(v + 0.5f) : (int)(v - 0.5f);
            *p = LC3_SAT16(s);
        }

        int nh = lc3_nh(dt, sr_pcm);
        dec->xs_off = dec->xs_off - dec->xh_off < nh ?
            dec->xs_off + ns : dec->xh_off;
    }

    if (concealed)
        *concealed = (ok[0] ? 0u : 1u) | (ok[1] ? 0u : 2u);

    return 0;
}

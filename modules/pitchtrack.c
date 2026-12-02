/*
 * pitchtrack
 *
 * Optional stable tracking path built on top of pitchamdf.  See
 * h/pitchtrack.h for the full description.  Everything here lives in a
 * separate translation unit and a separate object; the legacy
 * sp_pitchamdf code, struct layout and numeric behavior are unchanged.
 *
 * The tracker relies on two time-domain facts only:
 *
 *  - the AMDF cost of a candidate period (mean absolute difference
 *    between a signal and its lagged copy), evaluated over the most
 *    recent analysis window;
 *  - the last trusted period, expressed in the same sample units.
 *
 * No FFT, no extra material.  Near-octave neighborhoods are defined in
 * cents against the last trusted period.
 */

#include <stdlib.h>
#include <math.h>
#include <string.h>
#include "soundpipe.h"

/*
 * AMDF cost of a candidate period over the most recent `len` input
 * samples held in the tracker ring buffer.  Returned normalized by the
 * window RMS so costs from windows of different energy are comparable:
 * for a perfectly periodic window the cost tends to zero regardless of
 * level.  Ring order is newest-last.
 */
static SPFLOAT amdf_cost(sp_pitchtrack *t, int32_t peri, int32_t len)
{
    SPFLOAT *ring = t->ring;
    int32_t cap = t->ring_cap;
    int32_t start = t->ring_pos - len; /* may be negative */
    SPFLOAT acc = 0.0, sumsq = 0.0;
    int32_t n = len - peri;
    int32_t i;

    if (n <= 0 || peri <= 0) return -1.0;

    for (i = peri; i < len; i++) {
        SPFLOAT cur = ring[((start + i) % cap + cap) % cap];
        SPFLOAT prev = ring[((start + i - peri) % cap + cap) % cap];
        SPFLOAT d = cur - prev;
        acc += d > 0.0 ? d : -d;
        sumsq += cur * cur;
    }

    if (sumsq <= 0.0) return -1.0;
    SPFLOAT rms = (SPFLOAT)sqrt(sumsq / (SPFLOAT)n);
    return (acc / (SPFLOAT)n) / rms;
}

/*
 * Scan the AMDF costs within [lo, hi] and pick the minimum.  Costs that
 * differ by at most cost_tol count as equal scores; on an equal score
 * the shortest period wins.  AMDF costs are degenerate at exact integer
 * multiples of the true period, so preferring the shortest period among
 * genuine ties refuses an octave-down jump unless the longer period
 * scores strictly better.  The confirm_windows gate then filters brief
 * tie flips; the octave comparison below only accepts a jump whose
 * neighborhood has enough evidence.
 *
 * Returns 0 when no candidate in the range is valid, otherwise 1 and
 * stores the chosen period and its cost.
 */
static int best_in_range(sp_pitchtrack *t, int32_t lo, int32_t hi,
    int32_t len, int32_t *out_peri, SPFLOAT *out_cost)
{
    SPFLOAT best_cost = -1.0;
    int32_t best_peri = 0;
    int32_t p;

    if (lo < t->minperi) lo = t->minperi;
    if (hi > t->maxperi) hi = t->maxperi;

    for (p = lo; p <= hi; p++) {
        SPFLOAT c = amdf_cost(t, p, len);
        if (c < 0.0) continue;
        if (best_peri == 0 || c < best_cost - t->cost_tol) {
            best_cost = c;
            best_peri = p;
        } else if (c <= best_cost + t->cost_tol && p < best_peri) {
            /* equal score: shortest period wins */
            best_cost = c;
            best_peri = p;
        }
    }

    if (best_peri == 0) return 0;
    *out_peri = best_peri;
    *out_cost = best_cost;
    return 1;
}

/* Cent distance between two periods: 1200 * log2(f1/f0). */
static SPFLOAT cents_between(int32_t p0, int32_t p1)
{
    return (SPFLOAT)(1200.0 * log((SPFLOAT)p0 / (SPFLOAT)p1) / log(2.0));
}

/*
 * Bounds, in period units, of the +/- tol-cent neighborhood centered on
 * an exact unison / half / double multiple of the trusted period,
 * clamped to the engine's legal period range.
 */
static void cent_bounds(int32_t center, SPFLOAT tol,
    int32_t minperi, int32_t maxperi, int32_t *lo, int32_t *hi)
{
    SPFLOAT f = (SPFLOAT)pow(2.0, tol / 1200.0);
    SPFLOAT l = (SPFLOAT)center / f;
    SPFLOAT h = (SPFLOAT)center * f;
    int32_t ilo = (int32_t)floor(l);
    int32_t ihi = (int32_t)ceil(h);
    if (ilo < minperi) ilo = minperi;
    if (ihi > maxperi) ihi = maxperi;
    if (ilo < 1) ilo = 1;
    *lo = ilo;
    *hi = ihi;
}

int sp_pitchtrack_create(sp_pitchtrack **tp)
{
    *tp = malloc(sizeof(sp_pitchtrack));
    memset(*tp, 0, sizeof(sp_pitchtrack));
    return SP_OK;
}

int sp_pitchtrack_destroy(sp_pitchtrack **tp)
{
    sp_pitchtrack *t = *tp;
    if (t == NULL) return SP_NOT_OK;
    if (t->ring != NULL) free(t->ring);
    /* The engine is embedded, not separately allocated: release only the
     * auxiliary buffers it owns. */
    sp_auxdata_free(&t->amdf.median);
    if (t->amdf.rmsmedisize) sp_auxdata_free(&t->amdf.rmsmedian);
    sp_auxdata_free(&t->amdf.buffer);
    free(t);
    *tp = NULL;
    return SP_OK;
}

int sp_pitchtrack_init(sp_data *sp, sp_pitchtrack *t,
    SPFLOAT imincps, SPFLOAT imaxcps)
{
    int rc;

    memset(t, 0, sizeof(*t));

    rc = sp_pitchamdf_init(sp, &t->amdf, imincps, imaxcps);
    if (rc != SP_OK) return rc;

    /* Defaults: a permissive gate.  All four are public and may be
     * changed by the caller after init. */
    t->rms_thresh = 0.01f;
    t->cent_tol = 50.0f;       /* within a quarter tone of an exact octave */
    t->drop_windows = 3;
    t->confirm_windows = 3;
    t->cost_tol = 0.02f;

    t->locked = 0;
    t->trusted_peri = 0;
    t->low_count = 0;
    t->pend_count = 0;
    t->pend_peri = 0;
    t->pend_kind = 0;
    t->windows = 0;
    t->out_cps = 0.0;
    t->out_rms = 0.0;
    t->out_locked = 0;

    t->minperi = t->amdf.minperi;
    t->maxperi = t->amdf.maxperi;
    t->size = t->amdf.size;
    t->eng_prev_index = 0;
    t->srate = t->amdf.srate;

    /* One window of history: every lagged comparison stays inside the
     * same window (the first `peri` samples have no lagged partner). */
    t->ring_cap = t->size;
    t->ring = malloc(sizeof(SPFLOAT) * (size_t)t->ring_cap);
    t->ring_pos = 0;
    t->filled = 0;

    return SP_OK;
}

/*
 * Process one completed analysis window.  The ring holds the most recent
 * `size` input samples (newest-last).  This is the only function that
 * changes lock state; per-sample calls between windows repeat outputs.
 */
static void process_window(sp_pitchtrack *t)
{
    int32_t len = t->filled < t->size ? t->filled : t->size;
    int32_t p;
    SPFLOAT c;
    SPFLOAT rms = 0.0;
    int32_t start = t->ring_pos - len;
    SPFLOAT sumsq = 0.0;
    int32_t i;
    int32_t lo, hi;
    int32_t uni_p = 0, up_p = 0, down_p = 0;
    SPFLOAT uni_c = -1.0, up_c = -1.0, down_c = -1.0;
    int have_uni, have_up, have_down;

    t->windows++;

    /* RMS of the window: always reported, even below the gate. */
    for (i = 0; i < len; i++) {
        SPFLOAT v = t->ring[((start + i) % t->ring_cap + t->ring_cap)
            % t->ring_cap];
        sumsq += v * v;
    }
    if (len > 0) rms = (SPFLOAT)sqrt(sumsq / (SPFLOAT)len);
    t->out_rms = rms;

    if (rms < t->rms_thresh) {
        /* Low energy: report RMS but do not touch pitch smoothing. */
        t->low_count++;
        if (t->low_count >= t->drop_windows) {
            t->locked = 0;
            t->trusted_peri = 0;
            t->pend_count = 0;
            t->pend_peri = 0;
            t->pend_kind = 0;
        }
        t->out_locked = t->locked;
        if (t->locked) t->out_cps = t->srate / (SPFLOAT)t->trusted_peri;
        else t->out_cps = 0.0;
        return;
    }

    /* An energetic window resets the silence counter immediately. */
    t->low_count = 0;

    if (!t->locked) {
        /*
         * Re-lock freely over the whole legal range: a new phrase may
         * sit at any octave.  The tracker's own AMDF scan makes the
         * decision without inheriting any engine bias.
         */
        if (best_in_range(t, t->minperi, t->maxperi, len, &p, &c)) {
            t->locked = 1;
            t->trusted_peri = p;
            t->pend_count = 0;
            t->pend_peri = 0;
            t->pend_kind = 0;
            t->out_cps = t->srate / (SPFLOAT)p;
        } else {
            t->out_cps = 0.0;
        }
        t->out_locked = t->locked;
        return;
    }

    /* ---- locked: compare current, half and double period ---- */

    cent_bounds(t->trusted_peri, t->cent_tol,
        t->minperi, t->maxperi, &lo, &hi);
    have_uni = best_in_range(t, lo, hi, len, &uni_p, &uni_c);

    /* Octave up = half the period (double the frequency). */
    cent_bounds(t->trusted_peri / 2, t->cent_tol,
        t->minperi, t->maxperi, &lo, &hi);
    have_up = best_in_range(t, lo, hi, len, &up_p, &up_c);

    /* Octave down = double the period (half the frequency). */
    cent_bounds(2 * t->trusted_peri, t->cent_tol,
        t->minperi, t->maxperi, &lo, &hi);
    have_down = best_in_range(t, lo, hi, len, &down_p, &down_c);

    if (!have_uni) {
        /* Nothing periodic near the trusted pitch: keep holding, do not
         * let a single damaged window move the estimate. */
        t->pend_count = 0;
        t->pend_kind = 0;
        t->out_cps = t->srate / (SPFLOAT)t->trusted_peri;
        t->out_locked = 1;
        return;
    }

    /*
     * Pick the neighborhood with the best AMDF evidence.  Equal scores
     * resolve shortest-period-first (up > unison > down), matching the
     * tie rule inside best_in_range and refusing a spurious octave-down
     * lock on integer-multiple degeneracy.
     */
    p = uni_p;
    c = uni_c;
    int kind = 0;

    if (have_up && (up_c < c - t->cost_tol ||
        (up_c <= c + t->cost_tol && up_p < p))) {
        p = up_p; c = up_c; kind = +1;
    }
    if (have_down && down_c < c - t->cost_tol) {
        /* A longer period must beat the current pick strictly; on a tie
         * the shorter period keeps it. */
        p = down_p; c = down_c; kind = -1;
    }

    if (kind == 0) {
        /* Evidence supports staying: adopt any in-range drift at once and
         * cancel a pending jump. */
        t->trusted_peri = uni_p;
        t->pend_count = 0;
        t->pend_peri = 0;
        t->pend_kind = 0;
    } else {
        /*
         * Near-octave change with evidence.  Require the same kind of
         * jump, landing inside the same cent window, for confirm_windows
         * consecutive windows.  A single contradictory window resets it.
         */
        SPFLOAT jump_cents = cents_between(t->trusted_peri, p);
        int near_octave = (jump_cents > 1200.0 - t->cent_tol &&
            jump_cents < 1200.0 + t->cent_tol) ||
            (jump_cents < -1200.0 + t->cent_tol &&
             jump_cents > -1200.0 - t->cent_tol);

        if (near_octave && t->pend_kind == kind &&
            t->pend_count > 0 &&
            fabs(cents_between(t->pend_peri, p)) <= t->cent_tol) {
            t->pend_count++;
        } else if (near_octave) {
            t->pend_kind = kind;
            t->pend_peri = p;
            t->pend_count = 1;
        } else {
            t->pend_count = 0;
            t->pend_kind = 0;
            t->pend_peri = 0;
        }

        if (t->pend_count >= t->confirm_windows) {
            t->trusted_peri = t->pend_peri;
            t->pend_count = 0;
            t->pend_peri = 0;
            t->pend_kind = 0;
        }
    }

    t->out_cps = t->srate / (SPFLOAT)t->trusted_peri;
    t->out_locked = 1;
}

int sp_pitchtrack_compute(sp_data *sp, sp_pitchtrack *t, SPFLOAT *in,
    SPFLOAT *cps, SPFLOAT *rms, int *locked)
{
    SPFLOAT eng_cps = 0.0, eng_rms = 0.0;
    int32_t prev_index;

    /* The legacy engine still runs every sample, unchanged. */
    sp_pitchamdf_compute(sp, &t->amdf, in, &eng_cps, &eng_rms);
    (void)eng_cps; (void)eng_rms;

    /* Feed the tracker ring. */
    t->ring[t->ring_pos] = *in;
    t->ring_pos++;
    if (t->ring_pos >= t->ring_cap) t->ring_pos = 0;
    if (t->filled < t->ring_cap) t->filled++;

    /*
     * The engine wraps its write index from `size` back to `maxperi`
     * exactly when a window completes.  Detecting the wrap keeps the
     * tracker independent of the engine's internal window arithmetic.
     */
    prev_index = t->eng_prev_index;
    t->eng_prev_index = t->amdf.index;
    if (prev_index > t->amdf.index) {
        process_window(t);
    }

    *cps = t->out_cps;
    *rms = t->out_rms;
    *locked = t->out_locked;
    return SP_OK;
}

/*
 * pitchtrack test / demonstration.
 *
 * Generates a signal made of four phrases:
 *   1. fundamental mixed with a strong second harmonic (220 + 440 Hz)
 *   2. a genuine frequency doubling (440 Hz), i.e. a real octave jump
 *   3. a low energy gap long enough to drop the lock
 *   4. a new note after unlock at a different octave (110 Hz)
 *
 * The same samples are fed to two tracker instances with different
 * chunking schedules, interleaved call by call.  Every per-sample output
 * must be identical between the two, proving the last frame (and every
 * frame) does not depend on how calls are chunked.
 *
 * The whole scenario runs twice: confirm_windows = 1 and > 1.
 * Actual state transition points and cent errors are printed.
 */

#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "soundpipe.h"

#define SR 44100
#define PI 3.141592653589793

typedef struct {
    SPFLOAT cps;
    SPFLOAT rms;
    int locked;
} frame_t;

typedef struct {
    const char *name;
    size_t start;   /* first sample of the phrase */
    size_t len;
    SPFLOAT hz;     /* expected pitch, 0 = silence */
} phrase_t;

static SPFLOAT sample_at(size_t i, const phrase_t *ph) {
    SPFLOAT t = (SPFLOAT)i / SR;
    if (ph->hz == 0.0) {
        /* tiny noise floor, well below the gate */
        return 1e-5f * sinf(2.0f * (SPFLOAT)PI * 73.0f * t);
    }
    if (ph->hz == 220.0f) {
        /* fundamental with a dominant second harmonic */
        return 0.45f * sinf(2.0f * (SPFLOAT)PI * 220.0f * t)
             + 0.55f * sinf(2.0f * (SPFLOAT)PI * 440.0f * t);
    }
    if (ph->hz == 440.0f) {
        /* genuine frequency doubling: only the upper octave */
        return 0.7f * sinf(2.0f * (SPFLOAT)PI * 440.0f * t);
    }
    /* 110 Hz phrase, same strong-harmonic timbre */
    return 0.45f * sinf(2.0f * (SPFLOAT)PI * 110.0f * t)
         + 0.55f * sinf(2.0f * (SPFLOAT)PI * 220.0f * t);
}

static SPFLOAT cents_err(SPFLOAT got, SPFLOAT want) {
    return 1200.0 * log(got / want) / log(2.0);
}

static int run_scenario(int confirm_windows, const SPFLOAT *sig, size_t n,
    const phrase_t *phrases, int nphr, int32_t hop, int *failures) {
    sp_data *sp = NULL;
    sp_pitchtrack *tA = NULL, *tB = NULL;
    frame_t *A = malloc(sizeof(frame_t) * n);
    frame_t *B = malloc(sizeof(frame_t) * n);
    static const size_t schedA[] = {1, 7, 1, 13, 3};
    static const size_t schedB[] = {5, 5, 9, 2, 11};
    size_t pa = 0, pb = 0;
    size_t ia = 0, ib = 0;
    int rc = 0;

    sp_create(&sp);
    sp_pitchtrack_create(&tA);
    sp_pitchtrack_create(&tB);
    sp_pitchtrack_init(sp, tA, 100, 500);
    sp_pitchtrack_init(sp, tB, 100, 500);

    tA->rms_thresh = tB->rms_thresh = 0.01f;
    tA->drop_windows = tB->drop_windows = 3;
    tA->confirm_windows = tB->confirm_windows = confirm_windows;
    tB->cent_tol = tA->cent_tol;
    tB->cost_tol = tA->cost_tol;

    /* Interleave the two instances, each with its own chunk schedule. */
    while (pa < n || pb < n) {
        if (pa < n) {
            size_t cnt = schedA[ia % 5];
            if (cnt > n - pa) cnt = n - pa;
            for (size_t k = 0; k < cnt; k++) {
                SPFLOAT x = sig[pa];
                sp_pitchtrack_compute(sp, tA, &x,
                    &A[pa].cps, &A[pa].rms, &A[pa].locked);
                pa++;
            }
            ia++;
        }
        if (pb < n) {
            size_t cnt = schedB[ib % 5];
            if (cnt > n - pb) cnt = n - pb;
            for (size_t k = 0; k < cnt; k++) {
                SPFLOAT x = sig[pb];
                sp_pitchtrack_compute(sp, tB, &x,
                    &B[pb].cps, &B[pb].rms, &B[pb].locked);
                pb++;
            }
            ib++;
        }
    }

    printf("=== confirm_windows=%d ===\n", confirm_windows);

    /* Chunking invariance: every frame, including the last, must match. */
    int chunk_mismatch = 0;
    for (size_t i = 0; i < n; i++) {
        if (A[i].cps != B[i].cps || A[i].rms != B[i].rms ||
            A[i].locked != B[i].locked) {
            if (chunk_mismatch < 5)
                printf("  CHUNK MISMATCH at sample %zu\n", i);
            chunk_mismatch++;
        }
    }
    if (chunk_mismatch) {
        printf("  FAIL chunking invariance (%d mismatching frames)\n",
            chunk_mismatch);
        (*failures)++;
    } else {
        printf("  ok chunking invariance: %zu frames identical, "
               "last frame cps=%.3f rms=%.5f locked=%d\n",
            n, A[n - 1].cps, A[n - 1].rms, A[n - 1].locked);
    }

    /* State transition points (from instance A). */
    printf("  transitions (sample / window index):\n");
    int prev_locked = A[0].locked;
    SPFLOAT prev_cps = A[0].cps;
    size_t first_lock = (size_t)-1, last_drop = (size_t)-1;
    size_t oct_commit = (size_t)-1;
    for (size_t i = 1; i < n; i++) {
        if (A[i].locked != prev_locked) {
            printf("    locked %d->%d at sample %6zu (window ~%3zu) "
                   "cps=%.2f rms=%.4f\n",
                   prev_locked, A[i].locked, i, i / hop,
                   A[i].cps, A[i].rms);
            if (A[i].locked == 1 && first_lock == (size_t)-1)
                first_lock = i;
            if (A[i].locked == 0) last_drop = i;
            prev_locked = A[i].locked;
        }
        if (A[i].locked && prev_cps > 0.0 &&
            fabs(cents_err(A[i].cps, prev_cps)) > 100.0) {
            printf("    pitch jump   at sample %6zu (window ~%3zu) "
                   "cps %.2f -> %.2f (%.0f cents)\n",
                   i, i / hop, prev_cps, A[i].cps,
                   cents_err(A[i].cps, prev_cps));
            if (oct_commit == (size_t)-1 &&
                fabs(cents_err(A[i].cps, 440.0)) < 50.0)
                oct_commit = i;
        }
        prev_cps = A[i].cps;
    }

    /* Per-phrase steady-state accuracy: use the second half of each
     * phrase so window overlap at boundaries is excluded. */
    printf("  steady-state phrase accuracy:\n");
    for (int q = 0; q < nphr; q++) {
        const phrase_t *ph = &phrases[q];
        size_t s = ph->start + ph->len / 2;
        size_t e = ph->start + ph->len;
        SPFLOAT maxabs = 0.0, sum = 0.0;
        int cnt = 0, locked_cnt = 0;
        SPFLOAT rms_min = 1e9, rms_max = 0.0;
        for (size_t i = s; i < e; i++) {
            if (A[i].rms < rms_min) rms_min = A[i].rms;
            if (A[i].rms > rms_max) rms_max = A[i].rms;
            if (ph->hz == 0.0) continue;
            if (A[i].locked) {
                SPFLOAT ce = cents_err(A[i].cps, ph->hz);
                if (fabs(ce) > maxabs) maxabs = fabs(ce);
                sum += ce;
                cnt++;
                locked_cnt++;
            }
        }
        if (ph->hz == 0.0) {
            int gate_ok = rms_max < tA->rms_thresh && rms_min > 0.0;
            int unlocked = 1;
            for (size_t i = s; i < e; i++)
                if (A[i].locked) unlocked = 0;
            printf("    gap:      rms in [%.6f, %.6f] (gate %.4f), "
                   "locked throughout second half: %s -> %s\n",
                   rms_min, rms_max, tA->rms_thresh,
                   unlocked ? "no" : "YES",
                   (gate_ok && unlocked) ? "ok" : "FAIL");
            if (!(gate_ok && unlocked)) (*failures)++;
            continue;
        }
        SPFLOAT mean = cnt ? sum / cnt : 9999.0;
        int ok = locked_cnt > 0 && maxabs < 25.0;
        printf("    %5.0f Hz: locked frames %4d/%4zu, mean %+6.2f cents, "
               "max %6.2f cents, est %.2f Hz -> %s\n",
               ph->hz, locked_cnt, (e - s), mean, maxabs,
               cnt ? ph->hz * pow(2.0, mean / 1200.0) : 0.0,
               ok ? "ok" : "FAIL");
        if (!ok) (*failures)++;
    }

    /* Behavioral expectations against phrase boundaries. */
    size_t b2 = phrases[1].start;          /* true octave jump */
    size_t b3 = phrases[2].start;          /* silence */
    size_t b4 = phrases[3].start;          /* new note */

    if (first_lock > phrases[0].start + 10 * hop) {
        printf("  FAIL slow initial lock at sample %zu\n", first_lock);
        (*failures)++;
    }
    /* The harmonic-dominant phrase must never be tracked an octave high:
     * its steady estimate is already checked within 25 cents of 220. */

    if (oct_commit == (size_t)-1 || oct_commit < b2 ||
        oct_commit > b2 + (size_t)(confirm_windows + 4) * hop) {
        printf("  FAIL octave commit point %zu (boundary %zu, confirm %d)\n",
               oct_commit, b2, confirm_windows);
        (*failures)++;
    } else {
        printf("  ok real octave jump committed %zu samples (%zu windows) "
               "after boundary with confirm=%d\n",
               oct_commit - b2, (oct_commit - b2) / hop, confirm_windows);
    }

    if (last_drop == (size_t)-1 || last_drop < b3 ||
        last_drop > b3 + (size_t)(tA->drop_windows + 4) * hop) {
        printf("  FAIL lock drop point %zu (silence starts %zu)\n",
               last_drop, b3);
        (*failures)++;
    } else {
        printf("  ok lock dropped %zu samples (%zu windows) into gap\n",
               last_drop - b3, (last_drop - b3) / hop);
    }

    /* Re-lock at 110 Hz directly, never via 220, within a few windows. */
    size_t relock = (size_t)-1;
    for (size_t i = b4; i < n; i++) {
        if (A[i].locked && fabs(cents_err(A[i].cps, 110.0)) < 25.0) {
            relock = i;
            break;
        }
    }
    if (relock == (size_t)-1 || relock > b4 + 8 * hop) {
        printf("  FAIL re-lock at new octave (relock sample %zu)\n", relock);
        (*failures)++;
    } else {
        printf("  ok re-locked on new note at %.2f Hz, %zu samples "
               "(%zu windows) after phrase start\n",
               A[relock].cps, relock - b4, (relock - b4) / hop);
    }

    free(A);
    free(B);
    sp_pitchtrack_destroy(&tB);
    sp_pitchtrack_destroy(&tA);
    sp_destroy(&sp);
    return rc;
}

int main(void) {
    /* Window geometry of the engine at 100..500 Hz, 44.1 kHz. */
    int32_t maxperi = (int32_t)(0.5 + SR / 100.0); /* 441 */
    int32_t hop = maxperi;                         /* iexcps = 0 */
    int32_t win = maxperi + hop;                   /* size = 882 */

    phrase_t phrases[4];
    size_t per = (size_t)hop * 40;
    size_t gap = (size_t)hop * 20;
    size_t n = per * 3 + gap;

    phrases[0] = (phrase_t){"f0+2nd", 0,            per, 220.0};
    phrases[1] = (phrase_t){"2xf",   per,          per, 440.0};
    phrases[2] = (phrase_t){"gap",   2 * per,      gap, 0.0};
    phrases[3] = (phrase_t){"new",   2 * per + gap, per, 110.0};

    SPFLOAT *sig = malloc(sizeof(SPFLOAT) * n);
    for (size_t i = 0; i < n; i++) {
        int q = 0;
        if (i >= phrases[3].start) q = 3;
        else if (i >= phrases[2].start) q = 2;
        else if (i >= phrases[1].start) q = 1;
        sig[i] = sample_at(i, &phrases[q]);
    }
    printf("signal: %zu samples, window=%d hop=%d (%d ms), phrases "
           "[220+440 mix][440 pure][silence][110+220 mix]\n\n",
           n, win, hop, (int)(1000.0 * hop / SR));

    int failures = 0;
    run_scenario(1, sig, n, phrases, 4, hop, &failures);
    printf("\n");
    run_scenario(3, sig, n, phrases, 4, hop, &failures);

    printf("\n%s\n", failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED");
    free(sig);
    return failures ? 1 : 0;
}

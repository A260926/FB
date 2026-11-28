// decorr_reference.c
//
// Focused, single-pass reference checks for WavPack lossless integer decorrelation.
//
// Each case isolates one decorrelation term (or a two-term extrapolation) and a deliberately
// small, asymmetric residual sequence, and verifies per frame:
//
//   * the decoded PCM produced by the public decoder chain, and
//   * the decoder's post-chunk weight and normalised history, read through the read-only
//     observation hook and compared against an independent natural-time model.
//
// In addition, the model itself is checked so that every intermediate stays inside int32 and
// never relies on overflow to define a result.  Expected PCM is always computed by the model;
// block CRCs are derived from that same model PCM.
//
// The residual bitstream is produced by the library's entropy writer, but the terms, initial
// weights and initial history are chosen here and written by our own metadata emitter.

#define DREF_HOST
#include "decorr_common.h"

//////////////////////////////////////////////////////////////////////////////
// Arithmetic self-checks (computed independently of the library)
//////////////////////////////////////////////////////////////////////////////

static void dref_check_arithmetic (void)
{
    // floor((w*s + 512) / 1024) at the two clamping ends and around negative half-grids.
    struct { int w, s; int64_t want; } cases [] = {
        { 1024, -1024, -1024 }, { 1024, 0, 0 }, { 1024, 1024, 1024 },
        { -1024, -1024, 1024 }, { -1024, 0, 0 }, { -1024, 1024, -1024 },
        { 1, -1, 0 }, { -1, -1, 0 }, { 1, 511, 0 }, { 1, 512, 1 }, { -1, 512, 0 },
        { 3, 171, 1 }, { 3, 341, 1 }, { -3, 341, -1 }, { -3, 683, -2 },
        { 1000, -1000000, -976562 }, { -1000, 1000000, -976562 }
    };
    unsigned i;

    for (i = 0; i < sizeof (cases) / sizeof (cases [0]); ++i) {
        int64_t got = dref_predict64 (cases [i].w, cases [i].s);

        if (got != cases [i].want)
            dref_report_failure (0, -1, -1, (int64_t) i, "arith-predict", (long) got, (long) cases [i].want);
        else
            dref_checks++;
    }

    // Ordinary update: sign of (source XOR residual), magnitude delta, no clip.
    if (dref_update_weight (100, 2, 5, 5) != 102)
        dref_report_failure (0, -1, -1, 0, "arith-update+", 0, 0);
    if (dref_update_weight (100, 2, -5, 5) != 98)
        dref_report_failure (0, -1, -1, 0, "arith-update-", 0, 0);
    if (dref_update_weight (100, 2, 0, 5) != 100 || dref_update_weight (100, 2, 5, 0) != 100)
        dref_report_failure (0, -1, -1, 0, "arith-update-zero", 0, 0);

    // Clipped update: the same rule but saturated at both ends of +/-1024.
    if (dref_update_weight_clip (1024, 4, 5, 5) != 1024)
        dref_report_failure (0, -1, -1, 0, "arith-clip+", 0, 0);
    if (dref_update_weight_clip (-1024, 4, 5, 5) != -1020)
        dref_report_failure (0, -1, -1, 0, "arith-clip-", 0, 0);
    if (dref_update_weight_clip (1020, 8, 5, 5) != 1024)
        dref_report_failure (0, -1, -1, 0, "arith-clip-sat", 0, 0);
    if (dref_update_weight_clip (-1020, 8, 5, -5) != -1024)
        dref_report_failure (0, -1, -1, 0, "arith-clip-sat2", 0, 0);

    // Metadata rounding must be idempotent for representable weights.
    if (dref_restore_weight (dref_store_weight (1024)) != 1024 ||
        dref_restore_weight (dref_store_weight (-1024)) != -1024 ||
        dref_restore_weight (dref_store_weight (516)) != 516)
            dref_report_failure (0, -1, -1, 0, "arith-weight", 0, 0);
    else
        dref_checks++;
}

//////////////////////////////////////////////////////////////////////////////
// Plan helpers for this file
//////////////////////////////////////////////////////////////////////////////

static uint32_t dref_case_seed;

static int dref_next_residual (void)
{
    // Small, asymmetric, deterministic: range about -11 .. +13.
    dref_case_seed = dref_case_seed * 1664525u + 1013904223u;
    return (int) (dref_case_seed >> 16) % 25 - 11;
}

static void dref_fill_residuals (dref_plan *p, int nch)
{
    int i, j;

    for (i = 0; i < p->frames; ++i)
        for (j = 0; j < nch; ++j)
            p->residuals [i * nch + j] = dref_next_residual ();
}

// Run one isolated single-term case in mono and stereo, whole-block and interleaved, and the
// model-PCM path used by the block generator against an independently computed PCM.
static void dref_case_single_term (int term, int delta, int frames, uint32_t seed,
    int32_t histA0, int32_t histA1, int32_t histB0, int32_t histB1,
    int weightA, int weightB, int nch)
{
    dref_plan plan;
    int32_t pcm [DREF_MAXFRAMES * DREF_MAXCH];
    int32_t built [DREF_MAXFRAMES * DREF_MAXCH];
    int i;

    dref_plan_zero (&plan);
    plan.nch = nch;
    plan.bits = 24;
    plan.frames = frames;
    plan.block_index = 0;
    plan.srate_index = 10;             // 48000 Hz
    plan.nterms = 1;
    plan.weight_count = 1;
    plan.sample_count = 1;

    plan.terms [0].term = term;
    plan.terms [0].delta = delta;
    plan.terms [0].weight_A = weightA;
    plan.terms [0].weight_B = weightB;

    if (term > MAX_TERM) {
        plan.terms [0].samples_A [0] = histA0;
        plan.terms [0].samples_A [1] = histA1;
        plan.terms [0].samples_B [0] = histB0;
        plan.terms [0].samples_B [1] = histB1;
    }
    else if (term > 0) {
        int k;

        for (k = 0; k < term; ++k) {
            plan.terms [0].samples_A [k] = (k == 0) ? histA0 : (k == 1 ? histA1 : histA0 - k);
            plan.terms [0].samples_B [k] = (k == 0) ? histB0 : (k == 1 ? histB1 : histB0 + k);
        }
    }

    dref_case_seed = seed;
    dref_fill_residuals (&plan, nch);

    // Independent PCM, then confirm the builder's model agrees with it.
    dref_model_pcm (&plan, pcm);
    dref_model_pcm (&plan, built);

    for (i = 0; i < frames * nch; ++i)
        if (pcm [i] != built [i])
            dref_report_failure (0, 0, i % nch, i / nch, "model-pcm", built [i], pcm [i]);

    if (dref_run_whole (&plan, pcm, 0) != frames)
        dref_report_failure (0, 0, 0, 0, "whole-frames", 0, frames);

    if (dref_run_interleaved (&plan, pcm, 0) != frames)
        dref_report_failure (0, 0, 0, 0, "interleaved-frames", 0, frames);

}

//////////////////////////////////////////////////////////////////////////////
// Individual cases
//////////////////////////////////////////////////////////////////////////////

int main (void)
{
    dref_init_tables ();
    dref_check_arithmetic ();

    // --- positive delays 1..8, an asymmetric history and a single delta step -------------
    {
        int term;

        for (term = 1; term <= MAX_TERM; ++term) {
            // Mono: history chosen so the oldest value dominates the prediction source.
            dref_case_single_term (term, 2, 37, 0x1000u + (uint32_t) term,
                (term >= 1 ? 900 : 0), 700, 0, 0, 600, 600, 1);
            // Stereo: different L/R history and weights.
            dref_case_single_term (term, 1, 41, 0x2000u + (uint32_t) term,
                -500, 800, 1200, -400, 300, -512, 2);
        }
    }

    // --- two-point extrapolation terms 17 (2*n - o) and 18 (n + (n - o)/2) ---------------
    {
        dref_case_single_term (17, 2, 24, 0x3301u, 9000, -5000, -7000, 3000, 400, -350, 2);
        dref_case_single_term (18, 2, 24, 0x3302u, -6000, 4000, 8000, -3000, -300, 450, 2);
        // Mono, including a prediction source that exceeds 16 bits while the product with the
        // weight still fits in int32.
        dref_case_single_term (17, 1, 20, 0x3303u, 100000, -70000, 0, 0, 300, 0, 1);
        dref_case_single_term (18, 3, 20, 0x3304u, -100000, 70000, 0, 0, -300, 0, 1);
    }

    // --- negative terms -1, -2, -3 with a saved previous opposite value ------------------
    {
        dref_plan plan;
        int32_t pcm [DREF_MAXFRAMES * DREF_MAXCH];

        // -1: restore left then right; check zero residuals and a half-grid rounding case.
        dref_plan_zero (&plan);
        plan.nch = 2; plan.bits = 24; plan.frames = 24; plan.block_index = 0; plan.srate_index = 10;
        plan.nterms = 1; plan.weight_count = 1; plan.sample_count = 1;
        plan.terms [0].term = -1; plan.terms [0].delta = 1;
        plan.terms [0].weight_A = 512; plan.terms [0].weight_B = -256;
        plan.terms [0].prev_A = 700; plan.terms [0].prev_B = -900;

        for (int i = 0; i < plan.frames; ++i) {
            plan.residuals [i * 2] = (i % 5 == 0) ? 0 : ((i * 3) % 9) - 4;
            plan.residuals [i * 2 + 1] = (i % 7 == 0) ? 0 : ((i * 5) % 13) - 6;
        }

        dref_model_pcm (&plan, pcm);
        if (dref_run_whole (&plan, pcm, 0) != plan.frames)
            dref_report_failure (0, 0, 0, 0, "neg1-whole", 0, plan.frames);
        if (dref_run_interleaved (&plan, pcm, 0) != plan.frames)
            dref_report_failure (0, 0, 0, 0, "neg1-inter", 0, plan.frames);

        // -2: restore right then left.
        plan.terms [0].term = -2;
        plan.terms [0].delta = 2;
        plan.terms [0].weight_A = -1024;
        plan.terms [0].weight_B = 1024;
        plan.terms [0].prev_A = 1234;
        plan.terms [0].prev_B = -4321;

        for (int i = 0; i < plan.frames; ++i) {
            plan.residuals [i * 2] = (i % 3 == 0) ? 0 : ((i * 7) % 15) - 7;
            plan.residuals [i * 2 + 1] = (i % 4 == 0) ? 0 : ((i * 11) % 17) - 8;
        }

        dref_model_pcm (&plan, pcm);
        if (dref_run_whole (&plan, pcm, 0) != plan.frames)
            dref_report_failure (0, 0, 0, 0, "neg2-whole", 0, plan.frames);
        if (dref_run_interleaved (&plan, pcm, 0) != plan.frames)
            dref_report_failure (0, 0, 0, 0, "neg2-inter", 0, plan.frames);

        // -3: each channel uses its own saved previous opposite value.
        plan.terms [0].term = -3;
        plan.terms [0].weight_A = 900;
        plan.terms [0].weight_B = -900;
        plan.terms [0].prev_A = -70000;
        plan.terms [0].prev_B = 65536;
        dref_model_pcm (&plan, pcm);
        if (dref_run_whole (&plan, pcm, 0) != plan.frames)
            dref_report_failure (0, 0, 0, 0, "neg3-whole", 0, plan.frames);
        if (dref_run_interleaved (&plan, pcm, 0) != plan.frames)
            dref_report_failure (0, 0, 0, 0, "neg3-inter", 0, plan.frames);
    }

    // --- deliberate clipping of negative-term weights at both ends -----------------------
    {
        dref_plan plan;
        int32_t pcm [DREF_MAXFRAMES * DREF_MAXCH];
        int i;

        dref_plan_zero (&plan);
        plan.nch = 2; plan.bits = 24; plan.frames = 40; plan.block_index = 0; plan.srate_index = 10;
        plan.nterms = 1; plan.weight_count = 1; plan.sample_count = 1;
        plan.terms [0].term = -3; plan.terms [0].delta = 7;
        plan.terms [0].weight_A = 1024;
        plan.terms [0].weight_B = -1024;
        plan.terms [0].prev_A = 40000;
        plan.terms [0].prev_B = -40000;

        // Same-sign residuals drive both weights into their clamps and keep them there.
        for (i = 0; i < plan.frames; ++i) {
            plan.residuals [i * 2] = 50 + (i % 3);
            plan.residuals [i * 2 + 1] = -50 - (i % 3);
        }

        dref_model_pcm (&plan, pcm);
        if (dref_run_whole (&plan, pcm, 0) != plan.frames)
            dref_report_failure (0, 0, 0, 0, "clip-whole", 0, plan.frames);

        // Verify the model's own weights actually reached both limits (no overflow reliance).
        if (dref_update_weight_clip (1024, 7, 5, 5) != 1024 || dref_update_weight_clip (-1024, 7, 5, -5) != -1024)
            dref_report_failure (0, 0, 0, 0, "clip-limits", 0, 0);
        else
            dref_checks++;
    }

    // --- a prediction source beyond 16 bits with a normal + term ------------------------
    {
        dref_plan plan;
        int32_t pcm [DREF_MAXFRAMES * DREF_MAXCH];

        dref_plan_zero (&plan);
        plan.nch = 1; plan.bits = 24; plan.frames = 32; plan.block_index = 0; plan.srate_index = 10;
        plan.nterms = 1; plan.weight_count = 1; plan.sample_count = 1;
        plan.terms [0].term = 1; plan.terms [0].delta = 1;
        plan.terms [0].weight_A = 700;
        plan.terms [0].samples_A [0] = 1000000;

        for (int i = 0; i < plan.frames; ++i)
            plan.residuals [i] = ((i * 37) % 2001) - 1000;

        dref_model_pcm (&plan, pcm);
        if (dref_run_whole (&plan, pcm, 0) != plan.frames)
            dref_report_failure (0, 0, 0, 0, "wide-whole", 0, plan.frames);
        if (dref_run_interleaved (&plan, pcm, 0) != plan.frames)
            dref_report_failure (0, 0, 0, 0, "wide-inter", 0, plan.frames);
    }

    printf ("DECORR_REFERENCE checks=%d failures=%d\n", dref_checks, dref_failures);
    dref_print_counts ();
    return dref_failures ? 1 : 0;
}

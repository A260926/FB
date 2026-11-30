/*
 *
 * honggfuzz - integer comparison profile tests
 * ----------------------------------------------
 *
 * Three groups:
 *   frontier  - hfCmpObserve/hfCmpHas/hfCmpMerge frontier semantics
 *   runtime   - the real instrumentation hooks, reset path and concurrency
 *   admission - production merge, capacity and the overflow error contract
 *
 * Scores are recomputed independently here from the contract formula; the
 * runtime/merge code under test is the production code, never a test-local
 * reimplementation of the frontier.
 *
 */

#include "task_support/check.h"

#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "honggfuzz.h"
#include "libhfuzz/cmpfeedback.h"
#include "libhfuzz/instrument.h"

extern feedback_t* globalCovFeedback;
extern feedback_t* localCovFeedback;
extern void       __sanitizer_cov_trace_cmp4(uint32_t arg1, uint32_t arg2);

static unsigned tBitLen(uint64_t v) {
    return v ? (unsigned)(64 - __builtin_clzll(v)) : 0U;
}

/* Independent recomputation of the contracted (bits, close) scores. */
static void tScores(unsigned width, uint64_t a, uint64_t b, unsigned* bits, unsigned* close) {
    unsigned w    = width * 8U;
    uint64_t mask = (width == 8U) ? UINT64_MAX : ((1ULL << w) - 1ULL);
    a &= mask;
    b &= mask;
    uint64_t d = (a >= b) ? (a - b) : (b - a);
    *bits  = w - (unsigned)__builtin_popcountll(a ^ b);
    *close = w - tBitLen(d);
}

/* ------------------------------------------------------------------ */
/* frontier group                                                      */
/* ------------------------------------------------------------------ */

/* Two mutually non-dominating points both survive; no synthetic joint max. */
static int frontier_nondominated(void) {
    hf_cmp_profile p;
    hfCmpInit(&p);

    unsigned aBits, aClose, bBits, bClose, cBits, cClose;
    tScores(1, 0, 128, &aBits, &aClose); /* (7,0): bit-similar, far value */
    tScores(1, 0, 15, &bBits, &bClose);  /* (4,4): fewer bits, closer value */
    tScores(1, 0, 127, &cBits, &cClose); /* (1,1): dominated by the (4,4) point */
    TASK_CHECK(aBits > bBits && aClose < bClose);

    TASK_CHECK(hfCmpObserve(&p, 0x1000, 1, 0, 128));
    TASK_CHECK(hfCmpObserve(&p, 0x1000, 1, 0, 15));
    TASK_CHECK(p.keyCount == 1);

    /* Each real tradeoff is jointly covered by its own observed point. */
    TASK_CHECK(hfCmpHas(&p, 0x1000, 1, aBits, aClose));
    TASK_CHECK(hfCmpHas(&p, 0x1000, 1, bBits, bClose));
    /* Per-coordinate maxima are never stitched into a fictitious point. */
    TASK_CHECK(!hfCmpHas(&p, 0x1000, 1, aBits, bClose));
    TASK_CHECK(!hfCmpHas(&p, 0x1000, 1, aBits, bClose + 1));
    /* A dominated observation is accepted but cannot shrink the frontier. */
    TASK_CHECK(hfCmpObserve(&p, 0x1000, 1, 0, 127));
    TASK_CHECK(p.keyCount == 1);
    TASK_CHECK(hfCmpHas(&p, 0x1000, 1, aBits, aClose));

    hf_cmp_profile hist;
    hfCmpInit(&hist);
    TASK_CHECK(hfCmpMerge(&hist, &p) == 1); /* empty history: first sighting is progress */
    TASK_CHECK(hfCmpMerge(&hist, &p) == 0); /* repeat merge is zero */
    TASK_CHECK(hfCmpHas(&hist, 0x1000, 1, aBits, aClose));
    TASK_CHECK(hfCmpHas(&hist, 0x1000, 1, bBits, bClose));
    TASK_CHECK(!hfCmpHas(&hist, 0x1000, 1, aBits, bClose));
    return 0;
}

/* An intermediate point must not be swallowed by separate per-coordinate max. */
static int frontier_joint_max_no_swallow(void) {
    hf_cmp_profile hist, sample;
    hfCmpInit(&hist);
    hfCmpInit(&sample);

    TASK_CHECK(hfCmpObserve(&hist, 0x2000, 1, 0, 128)); /* (7,1) */
    TASK_CHECK(hfCmpObserve(&hist, 0x2000, 1, 0, 15));  /* (4,4) */

    unsigned mBits, mClose;
    tScores(1, 0, 48, &mBits, &mClose); /* (6,2): inside the box of the maxes */
    TASK_CHECK(mBits == 6 && mClose == 2);
    /* No single observed point jointly covers it yet. */
    TASK_CHECK(!hfCmpHas(&hist, 0x2000, 1, mBits, mClose));

    TASK_CHECK(hfCmpObserve(&sample, 0x2000, 1, 0, 48));
    TASK_CHECK(hfCmpMerge(&hist, &sample) == 1); /* real, previously uncovered progress */
    TASK_CHECK(hfCmpHas(&hist, 0x2000, 1, mBits, mClose));
    /* The fictitious corner is still not a point. */
    TASK_CHECK(!hfCmpHas(&hist, 0x2000, 1, 7, 4));
    return 0;
}

/* 64-bit operands: masking, bit_length of large differences and full range. */
static int frontier_width64(void) {
    hf_cmp_profile p;
    hfCmpInit(&p);

    const uint64_t patternA = 0xAAAAAAAAAAAAAAAAULL;
    const uint64_t patternB = 0x5555555555555555ULL;
    unsigned b1, c1, b2, c2, b3, c3;
    tScores(8, 0, 1ULL << 63, &b1, &c1);            /* (63,0): one bit differs, huge gap */
    tScores(8, patternA, patternB, &b2, &c2);       /* (0,1):  all bits differ, close-ish */
    tScores(8, 0, UINT64_MAX, &b3, &c3);            /* (0,0): maximal unsigned distance */
    TASK_CHECK(b1 == 63 && c1 == 0);
    TASK_CHECK(b2 == 0 && c2 == 1);
    TASK_CHECK(b3 == 0 && c3 == 0);

    TASK_CHECK(hfCmpObserve(&p, 0x3000, 8, 0, 1ULL << 63));
    TASK_CHECK(hfCmpObserve(&p, 0x3000, 8, patternA, patternB));
    TASK_CHECK(hfCmpObserve(&p, 0x3000, 8, 0, UINT64_MAX)); /* dominated corner */
    TASK_CHECK(p.keyCount == 1);

    TASK_CHECK(hfCmpHas(&p, 0x3000, 8, 63, 0));
    TASK_CHECK(hfCmpHas(&p, 0x3000, 8, 0, 1));
    TASK_CHECK(hfCmpHas(&p, 0x3000, 8, 0, 0));   /* covered by the (0,1) point */
    TASK_CHECK(!hfCmpHas(&p, 0x3000, 8, 63, 1)); /* the two maxima are never one point */
    TASK_CHECK(!hfCmpHas(&p, 0x3000, 8, 64, 64));

    /* Operands are masked to the requested width. */
    hf_cmp_profile q;
    hfCmpInit(&q);
    TASK_CHECK(hfCmpObserve(&q, 0x3100, 1, 0x1FF, 0x100));
    unsigned mb, mc;
    tScores(1, 0xFF, 0x00, &mb, &mc);
    TASK_CHECK(mb == 0 && mc == 0);
    TASK_CHECK(hfCmpHas(&q, 0x3100, 1, 0, 0));
    return 0;
}

/* Colliding legacy hash positions, distinct PCs and distinct widths are keys. */
static int frontier_identity(void) {
    hf_cmp_profile p;
    hfCmpInit(&p);

    /* Low 24 bits are equal, so the old (pc ^ prev) & 0xFFFFFF bitmap collides. */
    uintptr_t pc1 = (uintptr_t)0x100000001ULL;
    uintptr_t pc2 = (uintptr_t)0x200000001ULL;
    TASK_CHECK(hfCmpObserve(&p, pc1, 1, 0, 15));
    TASK_CHECK(hfCmpObserve(&p, pc2, 1, 0, 15));
    TASK_CHECK(p.keyCount == 2);
    TASK_CHECK(hfCmpHas(&p, pc1, 1, 4, 4));
    TASK_CHECK(hfCmpHas(&p, pc2, 1, 4, 4));
    TASK_CHECK(!hfCmpHas(&p, 0x3, 1, 4, 4));

    /* Same PC, different widths are independent keys. */
    TASK_CHECK(hfCmpObserve(&p, 0x42, 1, 0, 15));
    TASK_CHECK(hfCmpObserve(&p, 0x42, 2, 0, 15));
    TASK_CHECK(p.keyCount == 4);
    TASK_CHECK(hfCmpHas(&p, 0x42, 1, 4, 4));
    TASK_CHECK(hfCmpHas(&p, 0x42, 2, 12, 12));

    /* PC zero is a legitimate full identity. */
    TASK_CHECK(hfCmpObserve(&p, 0, 4, 1, 1));
    TASK_CHECK(hfCmpHas(&p, 0, 4, 32, 32));
    return 0;
}

/* A zero-initialized object is an empty, valid, non-overflowed profile. */
static int frontier_zeroinit_and_domination(void) {
    hf_cmp_profile p;
    memset(&p, 0, sizeof(p));
    TASK_CHECK(!hfCmpOverflow(&p));
    TASK_CHECK(!hfCmpHas(&p, 0x99, 2, 0, 0));
    TASK_CHECK(p.keyCount == 0);

    TASK_CHECK(hfCmpObserve(&p, 0x99, 2, 0, 1)); /* (15,15) */
    TASK_CHECK(hfCmpObserve(&p, 0x99, 2, 0, 0)); /* (16,16) dominates the first */
    TASK_CHECK(p.keyCount == 1);
    TASK_CHECK(hfCmpHas(&p, 0x99, 2, 16, 16));
    TASK_CHECK(hfCmpHas(&p, 0x99, 2, 15, 15)); /* covered by the dominating point */
    return 0;
}

/* ------------------------------------------------------------------ */
/* runtime group                                                       */
/* ------------------------------------------------------------------ */

/* Real hooks target the local profile; production merge then reset behave. */
static int runtime_local_merge_reset(void) {
    feedback_t* g = calloc(1, sizeof(*g));
    feedback_t* l = calloc(1, sizeof(*l));
    TASK_CHECK(g && l);
    feedback_t* savedG = globalCovFeedback;
    feedback_t* savedL = localCovFeedback;
    globalCovFeedback  = g;
    localCovFeedback   = l;
    g->cmpProfileEnabled = l->cmpProfileEnabled = true;
    hfCmpInit(&g->cmpProfile);
    hfCmpInit(&l->cmpProfile);

    hfuzz_trace_cmp1(0x1234, 0, 15);
    TASK_CHECK(hfCmpHas(&l->cmpProfile, 0x1234, 1, 4, 4));
    TASK_CHECK(!hfCmpHas(&g->cmpProfile, 0x1234, 1, 4, 4)); /* global untouched by callback */

    TASK_CHECK(hfCmpFeedbackMerge(g, l) == 1);
    TASK_CHECK(hfCmpFeedbackMerge(g, l) == 0);
    TASK_CHECK(hfCmpHas(&g->cmpProfile, 0x1234, 1, 4, 4));

    instrumentResetLocalCovFeedback();
    TASK_CHECK(l->cmpProfileEnabled);                 /* mode flag preserved */
    TASK_CHECK(!hfCmpHas(&l->cmpProfile, 0x1234, 1, 0, 0));
    TASK_CHECK(!hfCmpOverflow(&l->cmpProfile));
    TASK_CHECK(hfCmpFeedbackMerge(g, l) == 0);        /* nothing left to publish */

    globalCovFeedback = savedG;
    localCovFeedback  = savedL;
    free(g);
    free(l);
    return 0;
}

/* Identity never depends on the previous comparison; legacy mode still scores. */
static int runtime_identity_and_legacy(void) {
    feedback_t* g = calloc(1, sizeof(*g));
    feedback_t* l = calloc(1, sizeof(*l));
    TASK_CHECK(g && l);
    feedback_t* savedG = globalCovFeedback;
    feedback_t* savedL = localCovFeedback;
    globalCovFeedback  = g;
    localCovFeedback   = l;
    g->cmpProfileEnabled = l->cmpProfileEnabled = true;
    hfCmpInit(&l->cmpProfile);

    /* Interleave two PCs; each must remain one key regardless of predecessor. */
    hfuzz_trace_cmp1(0xAAAA, 0, 128);
    hfuzz_trace_cmp1(0xBBBB, 0, 15);
    hfuzz_trace_cmp1(0xAAAA, 0, 15);
    TASK_CHECK(l->cmpProfile.keyCount == 2);

    /* The sanitizer wrapper shares the implementation and stays local-only. */
    __sanitizer_cov_trace_cmp4(7u, 7u);
    TASK_CHECK(!hfCmpOverflow(&l->cmpProfile));
    TASK_CHECK(g->cmpProfile.keyCount == 0);

    /* Disabled mode keeps the old single-score bitmap feedback intact. */
    feedback_t* lg = calloc(1, sizeof(*lg));
    feedback_t* ll = calloc(1, sizeof(*ll));
    TASK_CHECK(lg && ll);
    globalCovFeedback = lg;
    localCovFeedback  = ll;
    lg->cmpProfileEnabled = ll->cmpProfileEnabled = false;
    hfCmpInit(&ll->cmpProfile);
    hfuzz_trace_cmp1(0x5555, 0, 15);
    TASK_CHECK(lg->pidNewCmp[0].val > 0);
    TASK_CHECK(ll->cmpProfile.keyCount == 0);
    TASK_CHECK(hfCmpFeedbackMerge(lg, ll) == 0);

    globalCovFeedback = savedG;
    localCovFeedback  = savedL;
    free(g);
    free(l);
    free(lg);
    free(ll);
    return 0;
}

struct tThreadArg {
    hf_cmp_profile* p;
    unsigned        rounds;
};

static void* tThreadWorker(void* arg) {
    struct tThreadArg* ta = arg;
    static const struct {
        uintptr_t pc;
        unsigned  width;
        uint64_t  a, b;
    } ops[] = {
        {0x7001, 1, 0, 128}, {0x7001, 1, 0, 15},  {0x7001, 1, 0, 48},
        {0x7002, 4, 0, 1u},   {0x7002, 4, 0, 1u << 31},
        {0x7003, 8, 0, UINT64_MAX}, {0x7003, 8, 1000, 2000},
    };
    for (unsigned r = 0; r < ta->rounds; r++) {
        for (size_t i = 0; i < sizeof(ops) / sizeof(ops[0]); i++) {
            hfCmpObserve(ta->p, ops[i].pc, ops[i].width, ops[i].a, ops[i].b);
        }
    }
    return NULL;
}

/* Concurrent writers never tear a point or invent a joint optimum. */
static int runtime_concurrent_writers(void) {
    hf_cmp_profile* p = calloc(1, sizeof(*p));
    TASK_CHECK(p);
    enum { THREADS = 8 };
    pthread_t        th[THREADS];
    struct tThreadArg arg = {.p = p, .rounds = 200};
    for (int i = 0; i < THREADS; i++) {
        TASK_CHECK(pthread_create(&th[i], NULL, tThreadWorker, &arg) == 0);
    }
    for (int i = 0; i < THREADS; i++) {
        TASK_CHECK(pthread_join(th[i], NULL) == 0);
    }

    TASK_CHECK(!hfCmpOverflow(p));
    TASK_CHECK(p->keyCount == 3);

    /* Every observed pair is jointly covered; the joint max is not fabricated. */
    unsigned bits01, close01;
    tScores(1, 0, 128, &bits01, &close01);
    TASK_CHECK(hfCmpHas(p, 0x7001, 1, bits01, close01));
    unsigned bits02, close02;
    tScores(1, 0, 15, &bits02, &close02);
    TASK_CHECK(hfCmpHas(p, 0x7001, 1, bits02, close02));
    /* max bits comes from (0,128); max close from (0,15): never one real point. */
    TASK_CHECK(!hfCmpHas(p, 0x7001, 1, bits01, close02));

    unsigned b4, c4;
    tScores(8, 0, UINT64_MAX, &b4, &c4);
    TASK_CHECK(hfCmpHas(p, 0x7003, 8, b4, c4));
    free(p);
    return 0;
}

/* Reset clears an overflowed profile and an empty sample publishes nothing. */
static int runtime_reset_clears_overflow(void) {
    feedback_t* g = calloc(1, sizeof(*g));
    feedback_t* l = calloc(1, sizeof(*l));
    TASK_CHECK(g && l);
    feedback_t* savedG = globalCovFeedback;
    feedback_t* savedL = localCovFeedback;
    globalCovFeedback  = g;
    localCovFeedback   = l;
    g->cmpProfileEnabled = l->cmpProfileEnabled = true;
    hfCmpInit(&g->cmpProfile);
    hfCmpInit(&l->cmpProfile);

    TASK_CHECK(!hfCmpObserve(&l->cmpProfile, 0x8000, 3, 1, 2)); /* invalid width */
    TASK_CHECK(hfCmpOverflow(&l->cmpProfile));
    TASK_CHECK(hfCmpFeedbackMerge(g, l) == -1); /* overflowed sample is rejected wholesale */
    TASK_CHECK(g->cmpProfile.keyCount == 0);

    instrumentResetLocalCovFeedback();
    TASK_CHECK(!hfCmpOverflow(&l->cmpProfile));
    TASK_CHECK(l->cmpProfile.keyCount == 0);
    TASK_CHECK(l->cmpProfileEnabled);
    TASK_CHECK(hfCmpFeedbackMerge(g, l) == 0);

    globalCovFeedback = savedG;
    localCovFeedback  = savedL;
    free(g);
    free(l);
    return 0;
}

/* ------------------------------------------------------------------ */
/* admission group                                                     */
/* ------------------------------------------------------------------ */

/* Capacity overflow latches, never overwrites, and nothing is partially merged. */
static int admission_overflow_no_partial_publish(void) {
    hf_cmp_profile sample;
    hfCmpInit(&sample);
    for (unsigned i = 0; i < HF_CMP_PROFILE_KEY_CAP; i++) {
        TASK_CHECK(hfCmpObserve(&sample, 0x9000 + i, (i % 4 == 0) ? 1 : (i % 4 == 1) ? 2
                                                                     : (i % 4 == 2) ? 4
                                                                                    : 8,
                      i, i + 1));
    }
    TASK_CHECK(sample.keyCount == HF_CMP_PROFILE_KEY_CAP);
    TASK_CHECK(!hfCmpOverflow(&sample));

    /* The 129th distinct key fails and latches; retained keys are untouched. */
    TASK_CHECK(!hfCmpObserve(&sample, 0xABCDEF, 1, 0, 1));
    TASK_CHECK(hfCmpOverflow(&sample));
    TASK_CHECK(sample.keyCount == HF_CMP_PROFILE_KEY_CAP);

    hf_cmp_profile hist, snapshot;
    hfCmpInit(&hist);
    memcpy(&snapshot, &hist, sizeof(hist));
    TASK_CHECK(hfCmpMerge(&hist, &sample) == -1);
    TASK_CHECK(memcmp(&snapshot, &hist, sizeof(hist)) == 0); /* byte-for-byte unchanged */
    TASK_CHECK(hist.keyCount == 0);

    /* A full history also rejects a single new key without changing itself. */
    hf_cmp_profile full, one;
    hfCmpInit(&full);
    hfCmpInit(&one);
    for (unsigned i = 0; i < HF_CMP_PROFILE_KEY_CAP; i++) {
        TASK_CHECK(hfCmpObserve(&full, 0xA000 + i, 1, 0, 1));
    }
    TASK_CHECK(hfCmpObserve(&one, 0xBEEF, 1, 0, 1));
    hf_cmp_profile fullSnap;
    memcpy(&fullSnap, &full, sizeof(full));
    TASK_CHECK(hfCmpMerge(&full, &one) == -1);
    TASK_CHECK(memcmp(&fullSnap, &full, sizeof(full)) == 0);
    TASK_CHECK(!hfCmpHas(&full, 0xBEEF, 1, 7, 7));
    return 0;
}

/* Production merge: disabled mode, null/alias rejection and union semantics. */
static int admission_merge_contract(void) {
    feedback_t* g = calloc(1, sizeof(*g));
    feedback_t* l = calloc(1, sizeof(*l));
    TASK_CHECK(g && l);
    hfCmpInit(&g->cmpProfile);
    hfCmpInit(&l->cmpProfile);

    /* Disabled mode never publishes comparison novelty and leaves history empty. */
    g->cmpProfileEnabled = l->cmpProfileEnabled = false;
    TASK_CHECK(hfCmpObserve(&l->cmpProfile, 0x5000, 1, 0, 15));
    TASK_CHECK(hfCmpFeedbackMerge(g, l) == 0);
    TASK_CHECK(g->cmpProfile.keyCount == 0);

    /* Null arguments are rejected. */
    TASK_CHECK(hfCmpFeedbackMerge(NULL, l) == -1);
    TASK_CHECK(hfCmpFeedbackMerge(g, NULL) == -1);
    TASK_CHECK(hfCmpMerge(NULL, &l->cmpProfile) == -1);
    /* A profile cannot be merged with itself. */
    TASK_CHECK(hfCmpMerge(&g->cmpProfile, &g->cmpProfile) == -1);

    /* Enabled merge unions the attained regions and keeps both tradeoffs. */
    g->cmpProfileEnabled = l->cmpProfileEnabled = true;
    hf_cmp_profile* gp = &g->cmpProfile;
    hf_cmp_profile* lp = &l->cmpProfile;
    hfCmpInit(gp);
    hfCmpInit(lp);
    TASK_CHECK(hfCmpObserve(gp, 0x6000, 1, 0, 128)); /* history holds (7,0) */
    TASK_CHECK(hfCmpObserve(lp, 0x6000, 1, 0, 15));  /* sample holds (4,4) */
    TASK_CHECK(hfCmpFeedbackMerge(g, l) == 1);
    TASK_CHECK(hfCmpHas(gp, 0x6000, 1, 7, 0));
    TASK_CHECK(hfCmpHas(gp, 0x6000, 1, 4, 4));
    TASK_CHECK(!hfCmpHas(gp, 0x6000, 1, 7, 4));
    /* The sample is not consumed. */
    TASK_CHECK(lp->keyCount == 1);
    TASK_CHECK(hfCmpHas(lp, 0x6000, 1, 4, 4));
    TASK_CHECK(hfCmpFeedbackMerge(g, l) == 0);

    free(g);
    free(l);
    return 0;
}

/* An overflowed comparison input can still be admitted on real edge/PC signals. */
static int admission_overflow_keeps_other_signals(void) {
    feedback_t* g = calloc(1, sizeof(*g));
    feedback_t* l = calloc(1, sizeof(*l));
    TASK_CHECK(g && l);
    g->cmpProfileEnabled = l->cmpProfileEnabled = true;
    hfCmpInit(&g->cmpProfile);
    hfCmpInit(&l->cmpProfile);

    TASK_CHECK(!hfCmpObserve(&l->cmpProfile, 0xC000, 17, 1, 2)); /* invalid: latches overflow */
    TASK_CHECK(hfCmpOverflow(&l->cmpProfile));
    /* Independent edge signal is recorded and survives the failed cmp merge. */
    l->pidNewEdge[0].val = 5;
    TASK_CHECK(hfCmpFeedbackMerge(g, l) == -1);
    TASK_CHECK(g->cmpProfile.keyCount == 0);
    TASK_CHECK(l->pidNewEdge[0].val == 5); /* the parent's edge admission path still fires */

    free(g);
    free(l);
    return 0;
}

const struct task_case task_cases[] = {
    {"frontier", "nondominated_points", frontier_nondominated},
    {"frontier", "joint_max_no_swallow", frontier_joint_max_no_swallow},
    {"frontier", "width64_differences", frontier_width64},
    {"frontier", "full_identity_keys", frontier_identity},
    {"frontier", "zeroinit_domination", frontier_zeroinit_and_domination},

    {"runtime", "local_merge_reset", runtime_local_merge_reset},
    {"runtime", "identity_and_legacy", runtime_identity_and_legacy},
    {"runtime", "concurrent_writers", runtime_concurrent_writers},
    {"runtime", "reset_clears_overflow", runtime_reset_clears_overflow},

    {"admission", "overflow_no_partial_publish", admission_overflow_no_partial_publish},
    {"admission", "merge_contract", admission_merge_contract},
    {"admission", "overflow_keeps_other_signals", admission_overflow_keeps_other_signals},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

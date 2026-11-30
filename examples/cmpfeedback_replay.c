/*
 *
 * honggfuzz - comparison frontier replay example
 * ------------------------------------------------
 *
 * Replays a fixed sequence of benign unsigned integer comparisons through the
 * real instrumentation callbacks, merges each per-input profile into the global
 * history with the production merge function, and verifies the two-dimensional
 * frontier. On success it writes a transcript containing the line
 * "cmp_frontier_ok" to the path given as the first argument.
 *
 * The whole program performs ordinary integer arithmetic only.
 *
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "honggfuzz.h"
#include "libhfuzz/cmpfeedback.h"
#include "libhfuzz/instrument.h"

extern feedback_t* globalCovFeedback;
extern feedback_t* localCovFeedback;

/* Real sanitizer constant-comparison hook; shares the profile core. */
extern void __sanitizer_cov_trace_const_cmp4(uint32_t arg1, uint32_t arg2);

struct replayOp {
    uintptr_t pc;
    unsigned  width;
    uint64_t  a;
    uint64_t  b;
};

/* One synthetic input: a handful of comparisons at distinct sites. */
static void replayInput(const struct replayOp* ops, size_t n) {
    for (size_t i = 0; i < n; i++) {
        switch (ops[i].width) {
        case 1:
            hfuzz_trace_cmp1(ops[i].pc, (uint8_t)ops[i].a, (uint8_t)ops[i].b);
            break;
        case 2:
            hfuzz_trace_cmp2(ops[i].pc, (uint16_t)ops[i].a, (uint16_t)ops[i].b);
            break;
        case 4:
            /* Exercise the sanitizer wrapper as well; it shares the core. */
            __sanitizer_cov_trace_const_cmp4((uint32_t)ops[i].a, (uint32_t)ops[i].b);
            break;
        default:
            hfuzz_trace_cmp8(ops[i].pc, ops[i].a, ops[i].b);
            break;
        }
    }
}

static int fail(FILE* out, const char* msg) {
    fprintf(stderr, "replay failed: %s\n", msg);
    if (out != NULL) {
        fprintf(out, "cmp_frontier_fail %s\n", msg);
        fclose(out);
    }
    return 1;
}

int main(int argc, char** argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: %s <output-path>\n", argv[0]);
        return 2;
    }

    FILE* out = fopen(argv[1], "w");
    if (out == NULL) {
        fprintf(stderr, "fopen(%s): %s\n", argv[1], strerror(errno));
        return 2;
    }

    feedback_t* g = calloc(1, sizeof(*g));
    feedback_t* l = calloc(1, sizeof(*l));
    if (g == NULL || l == NULL) {
        return fail(out, "alloc");
    }
    globalCovFeedback = g;
    localCovFeedback  = l;
    g->cmpProfileEnabled = l->cmpProfileEnabled = true;
    hfCmpInit(&g->cmpProfile);
    hfCmpInit(&l->cmpProfile);

    /* Input A: bit-similar but numerically far at site 0x1000 (scores 7,1). */
    const struct replayOp inputA[] = {
        {0x1000, 1, 0, 1ULL << 7},
        {0x2000, 8, 0, UINT64_MAX},
    };
    /* Input B: fewer matching bits but numerically closer (scores 4,4). */
    const struct replayOp inputB[] = {
        {0x1000, 1, 0, 15},
        {0x3000, 4, 1000, 1001},
    };

    replayInput(inputA, sizeof(inputA) / sizeof(inputA[0]));
    int first = hfCmpFeedbackMerge(g, l);
    if (first <= 0) {
        return fail(out, "first merge produced no progress");
    }
    fprintf(out, "merge_first keys=%d\n", first);
    instrumentResetLocalCovFeedback();

    replayInput(inputB, sizeof(inputB) / sizeof(inputB[0]));
    int second = hfCmpFeedbackMerge(g, l);
    if (second <= 0) {
        return fail(out, "non-dominating input produced no progress");
    }
    fprintf(out, "merge_second keys=%d\n", second);

    /* Replaying B again must be a duplicate: zero new comparison progress. */
    instrumentResetLocalCovFeedback();
    replayInput(inputB, sizeof(inputB) / sizeof(inputB[0]));
    int repeat = hfCmpFeedbackMerge(g, l);
    if (repeat != 0) {
        return fail(out, "repeated input reported progress");
    }
    fprintf(out, "merge_repeat keys=%d\n", repeat);

    /* Both tradeoffs survive; the fictitious joint maximum does not exist.
     * (0,128) -> (bits=7, close=0); (0,15) -> (bits=4, close=4). */
    if (!hfCmpHas(&g->cmpProfile, 0x1000, 1, 7, 0) ||
        !hfCmpHas(&g->cmpProfile, 0x1000, 1, 4, 4) ||
        hfCmpHas(&g->cmpProfile, 0x1000, 1, 7, 4)) {
        return fail(out, "frontier tradeoffs not preserved");
    }
    if (hfCmpOverflow(&g->cmpProfile)) {
        return fail(out, "unexpected overflow");
    }

    fprintf(out, "frontier_points=2 joint_max=absent\n");
    fprintf(out, "cmp_frontier_ok\n");
    if (fclose(out) != 0) {
        fprintf(stderr, "fclose(%s): %s\n", argv[1], strerror(errno));
        return 2;
    }

    free(g);
    free(l);
    return 0;
}

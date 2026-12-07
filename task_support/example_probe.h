#ifndef CONFIRMED_EXAMPLE_PROBE_H
#define CONFIRMED_EXAMPLE_PROBE_H
#include "chewing.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
/* Applied only while building the example, never while building the engine. */
static unsigned example_accept_calls, example_reject_calls;
static int example_ack(ChewingContext *ctx, uint64_t id, int accepted) {
    int result = chewing_ack_learning(ctx, id, accepted);
    if (!id || result != 0) { fprintf(stderr,"example decision failed\n"); exit(71); }
    if (accepted == 1) ++example_accept_calls;
    else if (accepted == 0) ++example_reject_calls;
    else exit(72);
    return result;
}
static void example_probe_finish(void) {
    if (!example_accept_calls || !example_reject_calls) {
        fprintf(stderr,"example needs real accept and reject\n"); fflush(stderr); _Exit(73);
    }
    puts("EXAMPLE_DECISIONS_COMPLETE");
}
__attribute__((constructor)) static void example_probe_setup(void) {
    if (atexit(example_probe_finish)) _Exit(74);
}
#define chewing_ack_learning example_ack
#endif

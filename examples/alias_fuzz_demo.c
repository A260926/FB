/* examples/alias_fuzz_demo.c - generate and replay one normal trace through
 * the real LibTomMath arithmetic, verify the reported result independently,
 * and print ALIAS_FUZZ_DEMO clean=1. */

#include "tools/alias_fuzz/af.h"
#include <stdio.h>
#include <string.h>

int main(void)
{
    char *text = NULL;
    size_t len = 0;
    af_options opt;
    af_result res;
    int ok = 0;

    opt.max_nodes = 4096;
    opt.max_candidates = 1000;
    opt.timeout_ms = 2000;
    opt.after_op = NULL;
    opt.user = NULL;

    if (af_generate(UINT64_C(7), 32, &text, &len) != 0) {
        fputs("demo: generation failed\n", stderr);
        return 1;
    }

    if (af_replay(text, len, &opt, &res) != 0) {
        fputs("demo: replay infrastructure failure\n", stderr);
        af_free(text);
        return 1;
    }

    /* A replayable trace must end clean with every node compared. */
    if ((res.status == AF_CLEAN) && (res.checked_nodes == 32))
        ok = 1;

    /* Re-running the same bytes must be deterministic. */
    if (ok) {
        af_result again;
        if ((af_replay(text, len, &opt, &again) != 0) ||
            (again.status != AF_CLEAN) ||
            (again.checked_nodes != 32))
            ok = 0;
    }

    af_free(text);
    printf("ALIAS_FUZZ_DEMO clean=%d\n", ok ? 1 : 0);
    return ok ? 0 : 1;
}

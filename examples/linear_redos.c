/*
 * examples/linear_redos.c
 *
 * Demonstrates the explicit non-backtracking path
 * (lre_linear_prepare / lre_linear_exec / lre_linear_free) on the two
 * ReDoS-shaped rules from the task:
 *
 *     ^(a+)+$
 *     ^(a|aa)+$
 *
 * The original lre_exec is a depth-first backtracking interpreter whose
 * split expansion is exponential on a long run of 'a' followed by a
 * rejection suffix.  The linear plan instead evaluates a fixed state
 * graph position by position: for a fixed plan the number of state
 * visits is O(M * (N+1)) (M = plan states, N = searched bytes) and the
 * resident capture state is O(M * (G+1)) (G = capture count).  There is
 * no per-start rerun of the whole match, no expansion of all split
 * choices and no fallback into the backtracking engine.
 *
 * Supported v1 surface (byte strings, no flags): byte literals, '.',
 * character classes and common escapes, concatenation, '|' branches,
 * ordinary and non-capturing groups, '^'/'$', and greedy/lazy '*', '+',
 * '?' over bodies that cannot match empty.  Backreferences, lookaround,
 * named groups, options and finite counted loops are rejected at
 * prepare time with status -3.
 *
 * The long rejection inputs are deliberately NEVER passed to lre_exec;
 * the synchronous engine is only used for short differential checks.
 * The marker LINEAR_DEMO_OK is printed only after every real match,
 * capture and work-statistic check below succeeds.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "libregexp.h"
#include "libregexp-linear.h"
#include "task_support/host.h"

static int g_fail;

#define DEMO_CHECK(x) do {                                              \
        if (!(x)) {                                                     \
            printf("DEMO_CHECK_FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); \
            g_fail = 1;                                                 \
        }                                                               \
    } while (0)

static uint8_t *make_a_run(int n, int with_bang)
{
    uint8_t *buf = (uint8_t *)malloc((size_t)n + 2);
    if (!buf) {
        printf("out of memory\n");
        exit(2);
    }
    memset(buf, 'a', (size_t)n);
    if (with_bang) {
        buf[n] = '!';
        buf[n + 1] = 0;
    } else {
        buf[n] = 0;
    }
    return buf;
}

typedef struct {
    const char *pattern;
    uint8_t *bc;
    int bc_len;
    int G;
    LRELinear *plan;
} DemoPlan;

static int demo_prepare(DemoPlan *d, TaskHost *host, const char *pattern)
{
    char err[256];
    int len = 0, status = 0;
    d->pattern = pattern;
    d->bc = lre_compile(&len, err, (int)sizeof(err), pattern,
                        strlen(pattern), 0, host);
    if (!d->bc) {
        printf("compile failed for [%s]: %s\n", pattern, err);
        return -1;
    }
    d->bc_len = len;
    d->G = lre_get_capture_count(d->bc);
    d->plan = lre_linear_prepare(d->bc, (size_t)len, host, &status);
    if (!d->plan) {
        printf("prepare failed for [%s] status=%d\n", pattern, status);
        return -1;
    }
    return 0;
}

static void demo_release(DemoPlan *d, TaskHost *host)
{
    lre_linear_free(d->plan);
    lre_realloc(host, d->bc, 0);
    d->plan = NULL;
    d->bc = NULL;
}

static long off(const uint8_t *p, const uint8_t *base)
{
    return p ? (long)(p - base) : -1L;
}

/* Short differential against the original synchronous engine. */
static void short_differential(TaskHost *host)
{
    struct { const char *pat; const char *text; int len; } cases[] = {
        {"^(a+)+$", "aaaa", 4},
        {"^(a+)+$", "aaaa!", 5},
        {"^(a|aa)+$", "aaaa", 4},
        {"^(a|aa)+$", "aaaaaaaa!", 9},
        {"(a|aa)+", "aaaa", 4},
        {"(a+?)(a*)", "aaaa", 4},
        {"(ab|a)b", "ab", 2},
        {"a|ab", "ab", 2},
        {"(a|(b))+", "aaaa", 4},
        {NULL, NULL, 0}
    };
    int i, checked = 0;
    for (i = 0; cases[i].pat; ++i) {
        char err[256];
        int blen, G, AC, status;
        uint8_t *bc = lre_compile(&blen, err, (int)sizeof(err), cases[i].pat,
                                  strlen(cases[i].pat), 0, host);
        LRELinear *plan;
        uint8_t **oldcap, **lincap;
        LRELinearStats st;
        int ro, rn, g, k;
        const uint8_t *text = (const uint8_t *)cases[i].text;
        DEMO_CHECK(bc != NULL);
        if (!bc)
            continue;
        G = lre_get_capture_count(bc);
        AC = lre_get_alloc_count(bc);
        oldcap = (uint8_t **)calloc((size_t)AC, sizeof(*oldcap));
        lincap = (uint8_t **)calloc((size_t)(2 * G), sizeof(*lincap));
        plan = lre_linear_prepare(bc, (size_t)blen, host, &status);
        DEMO_CHECK(plan != NULL && status == 0);
        if (!plan) {
            free(oldcap);
            free(lincap);
            lre_realloc(host, bc, 0);
            continue;
        }
        ro = lre_exec(oldcap, bc, text, 0, cases[i].len, 0, host);
        rn = lre_linear_exec(plan, lincap, text, 0, cases[i].len, &st);
        DEMO_CHECK(ro == rn);
        if (ro == 1 && rn == 1) {
            for (g = 0; g < G; ++g) {
                for (k = 0; k < 2; ++k) {
                    DEMO_CHECK(off(oldcap[2 * g + k], text) ==
                              off(lincap[2 * g + k], text));
                }
            }
            /* The task's pinned capture outcomes. */
            if (strcmp(cases[i].pat, "(a|aa)+") == 0 &&
                cases[i].len == 4) {
                DEMO_CHECK(off(lincap[2], text) == 3);
                DEMO_CHECK(off(lincap[3], text) == 4);
            }
            if (strcmp(cases[i].pat, "(a+?)(a*)") == 0) {
                DEMO_CHECK(off(lincap[2], text) == 0);
                DEMO_CHECK(off(lincap[3], text) == 1);
            }
            if (strcmp(cases[i].pat, "(ab|a)b") == 0) {
                DEMO_CHECK(off(lincap[2], text) == 0);
                DEMO_CHECK(off(lincap[3], text) == 1);
            }
        }
        ++checked;
        lre_linear_free(plan);
        free(oldcap);
        free(lincap);
        lre_realloc(host, bc, 0);
    }
    printf("short differential vs lre_exec: %d patterns OK\n", checked);
    DEMO_CHECK(checked == 9);
}

static uint64_t run_long_case(DemoPlan *d, int n)
{
    uint8_t *bad = make_a_run(n, 1);
    uint8_t *good = make_a_run(n, 0);
    uint8_t **cap = (uint8_t **)calloc((size_t)(2 * d->G), sizeof(*cap));
    LRELinearStats sb, sg;
    int rb, rg;
    uint64_t visits_bad;

    rb = lre_linear_exec(d->plan, cap, bad, 0, n + 1, &sb);
    rg = lre_linear_exec(d->plan, cap, good, 0, n, &sg);
    visits_bad = sb.state_visits;

    printf("  n=%4d reject a^%d!: ret=%d visits=%6llu M=%2llu "
           "peak_threads=%2llu cells=%3llu | accept a^%d: ret=%d visits=%6llu\n",
           n, n, rb, (unsigned long long)sb.state_visits,
           (unsigned long long)sb.program_states,
           (unsigned long long)sb.peak_threads,
           (unsigned long long)sb.peak_capture_cells,
           n, rg, (unsigned long long)sg.state_visits);

    /* Anchored redos must reject the bang suffix and accept the clean
     * run with the expected whole-match / group positions. */
    DEMO_CHECK(rb == 0);
    DEMO_CHECK(rg == 1);
    DEMO_CHECK(sb.program_states <= (uint64_t)(8 * (d->bc_len + 1)));
    DEMO_CHECK(sb.state_visits <=
               64 * (sb.program_states + 1) * (uint64_t)(n + 2));
    DEMO_CHECK(sb.peak_threads <= 8 * (sb.program_states + 1));
    DEMO_CHECK(sb.peak_capture_cells <=
               64 * (sb.program_states + 1) * (uint64_t)(d->G + 1));
    DEMO_CHECK(sg.state_visits <=
               64 * (sg.program_states + 1) * (uint64_t)(n + 1));
    DEMO_CHECK(cap[0] != NULL && off(cap[0], good) == 0);
    DEMO_CHECK(cap[1] != NULL && off(cap[1], good) == n);
    if (strcmp(d->pattern, "^(a|aa)+$") == 0) {
        DEMO_CHECK(off(cap[2], good) == n - 1);
        DEMO_CHECK(off(cap[3], good) == n);
    } else {
        DEMO_CHECK(off(cap[2], good) == 0);
        DEMO_CHECK(off(cap[3], good) == n);
    }

    free(cap);
    free(bad);
    free(good);
    return visits_bad;
}

int main(void)
{
    TaskHost host;
    DemoPlan p1, p2;
    uint64_t v200, v800;

    memset(&host, 0, sizeof(host));
    memset(&p1, 0, sizeof(p1));
    memset(&p2, 0, sizeof(p2));

    printf("LINEAR_REDOS_DEMO\n");
    printf("path: lre_linear_prepare -> lre_linear_exec (position-synchronous "
           "DP over the lre_compile bytecode)\n");
    printf("scope: no-flags 8-bit bytes; literals/dot/classes/escapes; "
           "concat; |; () and (?:); ^$; greedy/lazy */+/? with "
           "non-nullable bodies\n");
    printf("complexity: state_visits O(M*(N+1)); runtime capture cells "
           "O(M*(G+1)); resident state independent of text length\n");
    printf("note: long rejection inputs are not run through the backtracking "
           "lre_exec (exponential split expansion)\n");

    DEMO_CHECK(demo_prepare(&p1, &host, "^(a+)+$") == 0);
    DEMO_CHECK(demo_prepare(&p2, &host, "^(a|aa)+$") == 0);

    if (!g_fail && p1.plan) {
        printf("[1] rule %s\n", p1.pattern);
        v200 = run_long_case(&p1, 200);
        v800 = run_long_case(&p1, 800);
        printf("  scaling visits(800)/visits(200) = %.2f (linear expectation ~4.0)\n",
               v200 ? (double)v800 / (double)v200 : 0.0);
        DEMO_CHECK(v800 > 3 * v200 && v800 < 5 * v200);
    }
    if (!g_fail && p2.plan) {
        printf("[2] rule %s\n", p2.pattern);
        v200 = run_long_case(&p2, 200);
        v800 = run_long_case(&p2, 800);
        printf("  scaling visits(800)/visits(200) = %.2f (linear expectation ~4.0)\n",
               v200 ? (double)v800 / (double)v200 : 0.0);
        DEMO_CHECK(v800 > 3 * v200 && v800 < 5 * v200);
    }

    printf("[3] short differential and pinned capture outcomes\n");
    short_differential(&host);

    if (p1.plan)
        demo_release(&p1, &host);
    if (p2.plan)
        demo_release(&p2, &host);

    if (g_fail) {
        printf("LINEAR_DEMO_FAILED checks failed\n");
        return 1;
    }
    printf("all matches and work statistics verified\n");
    printf("LINEAR_DEMO_OK\n");
    return 0;
}

/*
 * tests/linear_cases.c - TASK_CHECK registered cases for the linear
 * libregexp execution path.  This file defines only task_cases (no main);
 * task_support/driver.c provides main and runs the four required groups.
 *
 * The priority group cross-checks the new path against the original
 * lre_exec on short subjects and pins the exact backtracking-visible
 * results called out by the task (left branch priority, greedy/lazy
 * choice, capture rollback/reset, empty matches, nonzero cindex).
 * The bounds group checks the reported work contract and argument
 * validation.  The unsupported group verifies prepare rejects the whole
 * retained bytecode of out-of-scope constructs with status -3.  The
 * lifecycle group covers releasing the source bytecode, interleaving
 * texts on one plan, and host allocation/timeout failure recovery.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "libregexp.h"
#include "libregexp-linear.h"
#include "task_support/check.h"
#include "task_support/host.h"

/* ------------------------------------------------------------------ */
/* small helpers                                                       */
/* ------------------------------------------------------------------ */

typedef struct {
    TaskHost host;
    uint8_t *bc;
    int blen;
    int G;
    LRELinear *plan;
    uint8_t **cap;
    int cap_n;
    LRELinearStats st;
    int ret;
} LinEnv;

static int env_open(LinEnv *e, const char *pat, int flags)
{
    char err[256];
    memset(e, 0, sizeof(*e));
    e->host.stop = 0;
    e->host.fail_at = 0;
    e->bc = lre_compile(&e->blen, err, (int)sizeof(err), pat,
                        strlen(pat), flags, &e->host);
    if (!e->bc) {
        fprintf(stderr, "env_open compile failed [%s]: %s\n", pat, err);
        return 0;
    }
    e->G = lre_get_capture_count(e->bc);
    {
        int status = 0;
        e->plan = lre_linear_prepare(e->bc, (size_t)e->blen, &e->host, &status);
        if (!e->plan) {
            fprintf(stderr, "env_open prepare failed [%s] status=%d\n", pat, status);
            return 0;
        }
    }
    e->cap_n = 2 * e->G;
    e->cap = (uint8_t **)calloc((size_t)e->cap_n, sizeof(*e->cap));
    if (!e->cap)
        return 0;
    return 1;
}

static int env_exec(LinEnv *e, const uint8_t *text, int len, int cindex)
{
    memset(&e->st, 0, sizeof(e->st));
    e->ret = lre_linear_exec(e->plan, e->cap, text, cindex, len, &e->st);
    return e->ret;
}

static long cap_off(const LinEnv *e, int idx, const uint8_t *text)
{
    return e->cap[idx] ? (long)(e->cap[idx] - text) : -1L;
}

static void env_close(LinEnv *e)
{
    if (e->cap)
        free(e->cap);
    if (e->plan)
        lre_linear_free(e->plan);
    if (e->bc)
        lre_realloc(&e->host, e->bc, 0);
    memset(e, 0, sizeof(*e));
}

/* Run one pattern/text/cindex through both engines and compare return
 * code and every ordinary capture offset.  Also check the stats bound
 * contract.  Returns 1 when everything matches. */
static int diff_one(const char *pat, const uint8_t *text, int len, int ci)
{
    TaskHost host;
    char err[256];
    int blen, G, AC, status;
    uint8_t *bc;
    uint8_t **oldcap, **newcap;
    LRELinear *plan;
    LRELinearStats st;
    int ro, rn, ok = 1, g, k;

    memset(&host, 0, sizeof(host));
    bc = lre_compile(&blen, err, (int)sizeof(err), pat, strlen(pat), 0, &host);
    if (!bc) {
        fprintf(stderr, "diff compile failed [%s]: %s\n", pat, err);
        return 0;
    }
    G = lre_get_capture_count(bc);
    AC = lre_get_alloc_count(bc);
    oldcap = (uint8_t **)calloc((size_t)AC, sizeof(*oldcap));
    newcap = (uint8_t **)calloc((size_t)AC, sizeof(*newcap));
    plan = lre_linear_prepare(bc, (size_t)blen, &host, &status);
    if (!plan) {
        fprintf(stderr, "diff prepare failed [%s] status=%d (expected accepted)\n",
                pat, status);
        ok = 0;
        goto out;
    }
    ro = lre_exec(oldcap, bc, text, ci, len, 0, &host);
    rn = lre_linear_exec(plan, newcap, text, ci, len, &st);
    if (ro != rn) {
        fprintf(stderr, "diff ret [%s] ci=%d old=%d new=%d\n", pat, ci, ro, rn);
        ok = 0;
    }
    if (ro == 1 && rn == 1) {
        for (g = 0; g < G; ++g) {
            for (k = 0; k < 2; ++k) {
                long oa = oldcap[2 * g + k] ? (long)(oldcap[2 * g + k] - text) : -1L;
                long ob = newcap[2 * g + k] ? (long)(newcap[2 * g + k] - text) : -1L;
                if (oa != ob) {
                    fprintf(stderr, "diff cap [%s] g=%d k=%d old=%ld new=%ld ci=%d\n",
                            pat, g, k, oa, ob, ci);
                    ok = 0;
                }
            }
        }
        {
            uint64_t M = st.program_states;
            uint64_t N = (uint64_t)(len - ci + 1);
            if (st.state_visits > 64 * (M + 1) * N ||
                st.peak_threads > 8 * (M + 1) ||
                st.peak_capture_cells > 64 * (M + 1) * (uint64_t)(G + 1) ||
                st.program_states > (uint64_t)(8 * (blen + 1))) {
                fprintf(stderr, "diff bounds [%s] v=%llu M=%llu t=%llu c=%llu G=%d blen=%d\n",
                        pat, (unsigned long long)st.state_visits,
                        (unsigned long long)M,
                        (unsigned long long)st.peak_threads,
                        (unsigned long long)st.peak_capture_cells, G, blen);
                ok = 0;
            }
        }
    }
    lre_linear_free(plan);
out:
    free(oldcap);
    free(newcap);
    lre_realloc(&host, bc, 0);
    return ok;
}

static int expect_prepare_status(const char *pat, int flags, int want)
{
    TaskHost host;
    char err[256];
    int blen, status = 999;
    uint8_t *bc;
    LRELinear *plan;
    memset(&host, 0, sizeof(host));
    bc = lre_compile(&blen, err, (int)sizeof(err), pat, strlen(pat), flags, &host);
    if (!bc) {
        fprintf(stderr, "unsupported-case compile unexpectedly failed [%s]: %s\n",
                pat, err);
        return 0;
    }
    plan = lre_linear_prepare(bc, (size_t)blen, &host, &status);
    if (want == 0) {
        int ok = (plan != NULL && status == 0);
        if (plan)
            lre_linear_free(plan);
        lre_realloc(&host, bc, 0);
        return ok;
    }
    if (plan)
        lre_linear_free(plan);
    lre_realloc(&host, bc, 0);
    return plan == NULL && status == want;
}

/* ------------------------------------------------------------------ */
/* group priority                                                      */
/* ------------------------------------------------------------------ */

static int case_priority_flagship(void)
{
    static const uint8_t aaaa[] = {'a', 'a', 'a', 'a'};
    LinEnv e;

    TASK_CHECK(env_open(&e, "(a|aa)+", 0));
    TASK_CHECK(env_exec(&e, aaaa, 4, 0) == 1);
    TASK_CHECK(e.ret == 1);
    TASK_CHECK(cap_off(&e, 0, aaaa) == 0);
    TASK_CHECK(cap_off(&e, 1, aaaa) == 4);
    TASK_CHECK(cap_off(&e, 2, aaaa) == 3); /* group 1 start */
    TASK_CHECK(cap_off(&e, 3, aaaa) == 4); /* group 1 end: last single a */
    TASK_CHECK(e.st.state_visits > 0);
    env_close(&e);

    TASK_CHECK(env_open(&e, "(a+?)(a*)", 0));
    TASK_CHECK(env_exec(&e, aaaa, 4, 0) == 1);
    TASK_CHECK(cap_off(&e, 0, aaaa) == 0);
    TASK_CHECK(cap_off(&e, 1, aaaa) == 4);
    TASK_CHECK(cap_off(&e, 2, aaaa) == 0); /* lazy group 1 takes one a */
    TASK_CHECK(cap_off(&e, 3, aaaa) == 1);
    TASK_CHECK(cap_off(&e, 4, aaaa) == 1); /* greedy group 2 takes rest */
    TASK_CHECK(cap_off(&e, 5, aaaa) == 4);
    env_close(&e);

    {
        static const uint8_t ab[] = {'a', 'b'};
        TASK_CHECK(env_open(&e, "(ab|a)b", 0));
        TASK_CHECK(env_exec(&e, ab, 2, 0) == 1);
        TASK_CHECK(cap_off(&e, 0, ab) == 0);
        TASK_CHECK(cap_off(&e, 1, ab) == 2);
        /* the failed "ab" alternative's group capture is rolled back */
        TASK_CHECK(cap_off(&e, 2, ab) == 0);
        TASK_CHECK(cap_off(&e, 3, ab) == 1);
        env_close(&e);
    }

    TASK_CHECK(env_open(&e, "(a+)+$", 0));
    TASK_CHECK(env_exec(&e, aaaa, 4, 0) == 1);
    TASK_CHECK(cap_off(&e, 0, aaaa) == 0);
    TASK_CHECK(cap_off(&e, 1, aaaa) == 4);
    TASK_CHECK(cap_off(&e, 2, aaaa) == 0);
    TASK_CHECK(cap_off(&e, 3, aaaa) == 4);
    env_close(&e);

    return 0;
}

static int case_priority_order_lazy_reset(void)
{
    static const uint8_t a4[] = {'a', 'a', 'a', 'a'};
    static const uint8_t a5[] = {'a', 'a', 'a', 'a', 'a'};
    static const uint8_t ab[] = {'a', 'b'};
    static const uint8_t btext[] = {'b'};
    LinEnv e;

    /* Left branch priority is preserved, not longest match. */
    TASK_CHECK(env_open(&e, "a|ab", 0));
    TASK_CHECK(env_exec(&e, ab, 2, 0) == 1);
    TASK_CHECK(cap_off(&e, 0, ab) == 0);
    TASK_CHECK(cap_off(&e, 1, ab) == 1);
    env_close(&e);

    TASK_CHECK(env_open(&e, "ab|a", 0));
    TASK_CHECK(env_exec(&e, ab, 2, 0) == 1);
    TASK_CHECK(cap_off(&e, 1, ab) == 2);
    env_close(&e);

    /* Greedy repeated group ends with the last iteration's capture. */
    TASK_CHECK(env_open(&e, "(a|aa)+", 0));
    TASK_CHECK(env_exec(&e, a5, 5, 0) == 1);
    TASK_CHECK(cap_off(&e, 2, a5) == 4);
    TASK_CHECK(cap_off(&e, 3, a5) == 5);
    env_close(&e);

    /* Lazy star can take the zero-width choice. */
    TASK_CHECK(env_open(&e, "a*?", 0));
    TASK_CHECK(env_exec(&e, a4, 4, 0) == 1);
    TASK_CHECK(cap_off(&e, 0, a4) == 0);
    TASK_CHECK(cap_off(&e, 1, a4) == 0);
    env_close(&e);

    /* Lazy plus still consumes at least one and prefers one. */
    TASK_CHECK(env_open(&e, "a+?", 0));
    TASK_CHECK(env_exec(&e, a4, 4, 0) == 1);
    TASK_CHECK(cap_off(&e, 1, a4) == 1);
    env_close(&e);

    /* Lazy star followed by greedy star: group 1 is the empty first
     * choice (0:0), group 2 owns all four a's. */
    TASK_CHECK(env_open(&e, "(a*?)(a*)", 0));
    TASK_CHECK(env_exec(&e, a4, 4, 0) == 1);
    TASK_CHECK(cap_off(&e, 2, a4) == 0);
    TASK_CHECK(cap_off(&e, 3, a4) == 0);
    TASK_CHECK(cap_off(&e, 4, a4) == 0);
    TASK_CHECK(cap_off(&e, 5, a4) == 4);
    env_close(&e);

    /* A group whose alternative never participates is NULL. */
    TASK_CHECK(env_open(&e, "(a)|b", 0));
    TASK_CHECK(env_exec(&e, btext, 1, 0) == 1);
    TASK_CHECK(cap_off(&e, 0, btext) == 0);
    TASK_CHECK(cap_off(&e, 1, btext) == 1);
    TASK_CHECK(e.cap[2] == NULL && e.cap[3] == NULL);
    env_close(&e);

    /* Optional group skipped on a non-matching atom stays NULL while
     * the overall empty match still succeeds. */
    TASK_CHECK(env_open(&e, "(a)?", 0));
    TASK_CHECK(env_exec(&e, btext, 1, 0) == 1);
    TASK_CHECK(cap_off(&e, 0, btext) == 0);
    TASK_CHECK(cap_off(&e, 1, btext) == 0);
    TASK_CHECK(e.cap[2] == NULL && e.cap[3] == NULL);
    env_close(&e);

    /* Inner group only present in one alternative of a repeated body is
     * reset to non-participation on the winning last iteration. */
    TASK_CHECK(env_open(&e, "(a|(b))+", 0));
    TASK_CHECK(env_exec(&e, a4, 4, 0) == 1);
    TASK_CHECK(e.cap[4] == NULL && e.cap[5] == NULL); /* group 2 */
    TASK_CHECK(cap_off(&e, 2, a4) == 3);
    TASK_CHECK(cap_off(&e, 3, a4) == 4);
    env_close(&e);

    return 0;
}

static int case_priority_empty_nul_cindex(void)
{
    static const uint8_t abc[] = {'a', 'b', 'c'};
    static const uint8_t nultext[] = {'a', 0, 'b'};
    static const uint8_t zzzaaaa[] = {'z', 'z', 'z', 'a', 'a', 'a', 'a'};
    LinEnv e;

    /* Empty expression matches at the current start (0). */
    TASK_CHECK(env_open(&e, "", 0));
    TASK_CHECK(env_exec(&e, abc, 3, 0) == 1);
    TASK_CHECK(cap_off(&e, 0, abc) == 0);
    TASK_CHECK(cap_off(&e, 1, abc) == 0);
    env_close(&e);

    /* Empty expression at a nonzero cindex reports that position. */
    TASK_CHECK(env_open(&e, "", 0));
    TASK_CHECK(env_exec(&e, abc, 3, 2) == 1);
    TASK_CHECK(cap_off(&e, 0, abc) == 2);
    TASK_CHECK(cap_off(&e, 1, abc) == 2);
    env_close(&e);

    /* Empty text with empty expression. */
    TASK_CHECK(env_open(&e, "", 0));
    TASK_CHECK(env_exec(&e, NULL, 0, 0) == 1);
    TASK_CHECK(e.cap[0] != NULL && e.cap[1] != NULL);
    env_close(&e);

    /* Empty group participates as a zero-width capture. */
    TASK_CHECK(env_open(&e, "()", 0));
    TASK_CHECK(env_exec(&e, abc, 3, 0) == 1);
    TASK_CHECK(cap_off(&e, 0, abc) == 0);
    TASK_CHECK(cap_off(&e, 1, abc) == 0);
    TASK_CHECK(cap_off(&e, 2, abc) == 0);
    TASK_CHECK(cap_off(&e, 3, abc) == 0);
    env_close(&e);

    /* ^$ matches only the empty buffer. */
    TASK_CHECK(env_open(&e, "^$", 0));
    TASK_CHECK(env_exec(&e, NULL, 0, 0) == 1);
    env_close(&e);
    TASK_CHECK(env_open(&e, "^$", 0));
    TASK_CHECK(env_exec(&e, abc, 3, 0) == 0);
    env_close(&e);

    /* Text may contain NUL: '.' matches the NUL byte (only LF/CR are
     * excluded by the ordinary dot semantics), positions stay byte based. */
    TASK_CHECK(env_open(&e, "a.b", 0));
    TASK_CHECK(env_exec(&e, nultext, 3, 0) == 1);
    TASK_CHECK(cap_off(&e, 0, nultext) == 0);
    TASK_CHECK(cap_off(&e, 1, nultext) == 3);
    env_close(&e);

    /* A NUL byte matched through an explicit byte escape class in the
     * rule source (the C literal keeps the backslash characters). */
    TASK_CHECK(env_open(&e, "a[\\x00]b", 0));
    TASK_CHECK(env_exec(&e, nultext, 3, 0) == 1);
    TASK_CHECK(cap_off(&e, 1, nultext) == 3);
    env_close(&e);

    /* Nonzero cindex searches from that offset with old entry meaning:
     * the unanchored repetition finds the a-run at offset 3. */
    TASK_CHECK(env_open(&e, "(a|aa)+", 0));
    TASK_CHECK(env_exec(&e, zzzaaaa, 7, 3) == 1);
    TASK_CHECK(cap_off(&e, 0, zzzaaaa) == 3);
    TASK_CHECK(cap_off(&e, 1, zzzaaaa) == 7);
    TASK_CHECK(cap_off(&e, 2, zzzaaaa) == 6);
    TASK_CHECK(cap_off(&e, 3, zzzaaaa) == 7);
    env_close(&e);

    /* cindex == length is a valid empty search position. */
    TASK_CHECK(env_open(&e, "", 0));
    TASK_CHECK(env_exec(&e, abc, 3, 3) == 1);
    TASK_CHECK(cap_off(&e, 0, abc) == 3);
    TASK_CHECK(cap_off(&e, 1, abc) == 3);
    env_close(&e);

    /* A literal cannot match past the end. */
    TASK_CHECK(env_open(&e, "a", 0));
    TASK_CHECK(env_exec(&e, abc, 3, 3) == 0);
    TASK_CHECK(e.cap[0] == NULL && e.cap[1] == NULL);
    env_close(&e);

    return 0;
}

static int case_priority_differential_matrix(void)
{
    static const char *pats[] = {
        "a", "b", ".", "..", "a.c", "[abc]", "[^abc]", "[a-z]", "[^a-z]",
        "\\d", "\\D", "\\w", "\\W", "\\s", "\\S", "\\n", "\\t", "\\r",
        "\\\\", "\\.", "^a", "a$", "^a$", "^$", "ab", "abc", "a|b",
        "ab|cd", "a|b|c", "a|ab", "ab|a", "(a)", "(ab)", "(?:a)",
        "(a)(b)", "(a|b)", "(ab|a)", "(ab|a)b", "(a|aa)+", "(a+)+",
        "(a+?)(a*)", "(a*?)(a*)", "a*", "a+", "a?", "a*?", "a+?",
        "a??", "(a?" "?)", "a{0,1}", "a{1,}", "a{0,}", "(a|b)*",
        "(a|b)+", "(a|b)?", "(a|b)*?", "(a|b)+?", "(a|aa)+?",
        "^(a+)+$", "^(a|aa)+$", "^(a|aa)+", "^(a+)+", "(a+)+$",
        "()", "(())", "(a)()", "a|", "|a", "(a|)", "(|a)",
        "[a-cx-z]", "[\\d]", "[\\s]", "a{0}",
        "(a|b){0,1}", "(a|b){1,}", "(?:ab|cd)+", "(a|b|c)*",
        "((a|b)+)+", "(a+|b+)+", "(a*b)+", "(ab|aba)+", "(a|ab)*",
        "(x|xx)+x", "^(a|b)+$", "[a-z]+", "[^a-z]+", "\\d+", "\\s*",
        "a??b", "a*?b", "a+?b", "(a+)(b+)", "(a|b)(c|d)",
        "(a|(b))+", "(a)|b", "(a)?", "(a*?)", "(a+?)",
        NULL
    };
    static const struct { const uint8_t *s; int len; } texts[] = {
        {(const uint8_t *)"", 0},
        {(const uint8_t *)"a", 1}, {(const uint8_t *)"b", 1},
        {(const uint8_t *)"ab", 2}, {(const uint8_t *)"ba", 2},
        {(const uint8_t *)"aa", 2}, {(const uint8_t *)"aaa", 3},
        {(const uint8_t *)"aaaa", 4}, {(const uint8_t *)"aaaaa", 5},
        {(const uint8_t *)"aaaa!", 5},
        {(const uint8_t *)"aaaaaaaaaaaaaaaaaaaa!", 21},
        {(const uint8_t *)"aaaaaaaaaaaaaaaaaaaa", 20},
        {(const uint8_t *)"abc", 3}, {(const uint8_t *)"abab", 4},
        {(const uint8_t *)"abb", 3}, {(const uint8_t *)"aabb", 4},
        {(const uint8_t *)"a\nb", 3}, {(const uint8_t *)"a\rb", 3},
        {(const uint8_t *)"a\tb", 3}, {(const uint8_t *)"0123", 4},
        {(const uint8_t *)"abc123", 6}, {(const uint8_t *)"   ", 3},
        {(const uint8_t *)"\n", 1}, {(const uint8_t *)"\r\n", 2},
        {(const uint8_t *)"a\n", 2}, {(const uint8_t *)"A", 1},
        {(const uint8_t *)"\xff", 1}, {(const uint8_t *)"a\xff", 2},
        {(const uint8_t *)"a\x00" "b", 3},
        {(const uint8_t *)"aaaaaaab", 7}, {(const uint8_t *)"ababab", 6},
        {(const uint8_t *)"zzzaaaa", 7},
        {NULL, 0}
    };
    int pi, ti;
    for (pi = 0; pats[pi]; ++pi) {
        for (ti = 0; texts[ti].s; ++ti) {
            int len = texts[ti].len;
            int cis[3];
            int nci = 1, ci;
            cis[0] = 0;
            if (len > 0) {
                cis[nci++] = len;
                if (len >= 2)
                    cis[nci++] = len / 2;
            }
            for (ci = 0; ci < nci; ++ci)
                TASK_CHECK(diff_one(pats[pi], texts[ti].s, len, cis[ci]));
        }
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* group bounds                                                        */
/* ------------------------------------------------------------------ */

static int case_bounds_long_redos_stats(void)
{
    static const char *pats[] = {"^(a+)+$", "^(a|aa)+$", NULL};
    int pi;
    for (pi = 0; pats[pi]; ++pi) {
        int n;
        for (n = 64; n <= 512; n *= 4) {
            uint8_t *bad = (uint8_t *)malloc((size_t)n + 2);
            uint8_t *good = (uint8_t *)malloc((size_t)n + 1);
            LinEnv e;
            uint64_t visits_bad, visits_good, M, G;
            TASK_CHECK(bad && good);
            memset(bad, 'a', (size_t)n);
            bad[n] = '!';
            bad[n + 1] = 0;
            memset(good, 'a', (size_t)n);
            good[n] = 0;

            TASK_CHECK(env_open(&e, pats[pi], 0));
            G = (uint64_t)e.G;

            TASK_CHECK(env_exec(&e, bad, n + 1, 0) == 0);
            M = e.st.program_states;
            visits_bad = e.st.state_visits;
            TASK_CHECK(M >= 1);
            TASK_CHECK(M <= (uint64_t)(8 * (e.blen + 1)));
            TASK_CHECK(visits_bad > 0);
            TASK_CHECK(e.st.peak_threads <= 8 * (M + 1));
            TASK_CHECK(e.st.peak_capture_cells <=
                       64 * (M + 1) * (G + 1));
            TASK_CHECK(visits_bad <= 64 * (M + 1) * (uint64_t)(n + 2));
            /* Work is a small constant multiple of M per position. */
            TASK_CHECK(visits_bad <= 8 * M * (uint64_t)(n + 2) + 64);

            TASK_CHECK(env_exec(&e, good, n, 0) == 1);
            visits_good = e.st.state_visits;
            TASK_CHECK(e.cap[0] != NULL && e.cap[1] != NULL);
            TASK_CHECK(cap_off(&e, 0, good) == 0);
            TASK_CHECK(cap_off(&e, 1, good) == n);
            if (pi == 1) {
                /* (a|aa)+ keeps the last single a as group 1. */
                TASK_CHECK(cap_off(&e, 2, good) == n - 1);
                TASK_CHECK(cap_off(&e, 3, good) == n);
            } else {
                TASK_CHECK(cap_off(&e, 2, good) == 0);
                TASK_CHECK(cap_off(&e, 3, good) == n);
            }
            TASK_CHECK(visits_good <= 64 * (M + 1) * (uint64_t)(n + 1));
            env_close(&e);
            free(bad);
            free(good);
        }
    }
    /* Linear scaling: doubling the text roughly doubles visits. */
    {
        LinEnv e;
        uint8_t *buf = (uint8_t *)malloc(1024);
        uint64_t v1, v2;
        TASK_CHECK(buf != NULL);
        TASK_CHECK(env_open(&e, "^(a|aa)+$", 0));
        memset(buf, 'a', 128);
        buf[128] = '!';
        TASK_CHECK(env_exec(&e, buf, 129, 0) == 0);
        v1 = e.st.state_visits;
        memset(buf, 'a', 256);
        buf[256] = '!';
        TASK_CHECK(env_exec(&e, buf, 257, 0) == 0);
        v2 = e.st.state_visits;
        TASK_CHECK(v2 > v1 * 3 / 2);
        TASK_CHECK(v2 < v1 * 3); /* O(n), not exponential */
        env_close(&e);
        free(buf);
    }
    return 0;
}

static int case_bounds_api_validation(void)
{
    static const uint8_t abc[] = {'a', 'b', 'c'};
    LinEnv e;
    LRELinearStats st;
    uint8_t **cap;

    TASK_CHECK(env_open(&e, "a", 0));
    cap = e.cap;

    TASK_CHECK(lre_linear_exec(NULL, cap, abc, 0, 3, &st) == -4);
    TASK_CHECK(lre_linear_exec(e.plan, NULL, abc, 0, 3, &st) == -4);
    TASK_CHECK(lre_linear_exec(e.plan, cap, abc, -1, 3, &st) == -4);
    TASK_CHECK(lre_linear_exec(e.plan, cap, abc, 4, 3, &st) == -4);
    TASK_CHECK(lre_linear_exec(e.plan, cap, abc, 0, -1, &st) == -4);
    TASK_CHECK(lre_linear_exec(e.plan, cap, NULL, 0, 3, &st) == -4);
    TASK_CHECK(lre_linear_exec(e.plan, cap, abc, 0, 3, NULL) == -4);

    /* Invalid calls leave the plan usable. */
    TASK_CHECK(env_exec(&e, abc, 3, 0) == 1);
    TASK_CHECK(cap_off(&e, 0, abc) == 0);
    TASK_CHECK(cap_off(&e, 1, abc) == 1);
    env_close(&e);

    /* NULL text is allowed exactly at length 0 with a stable view. */
    TASK_CHECK(env_open(&e, "", 0));
    TASK_CHECK(lre_linear_exec(e.plan, e.cap, NULL, 0, 0, &e.st) == 1);
    TASK_CHECK(e.cap[0] != NULL && e.cap[1] != NULL);
    TASK_CHECK(e.cap[0] == e.cap[1]);
    env_close(&e);

    /* free(NULL) is harmless. */
    lre_linear_free(NULL);
    return 0;
}

/* ------------------------------------------------------------------ */
/* group unsupported                                                    */
/* ------------------------------------------------------------------ */

static int case_unsupported_structures(void)
{
    /* Backreferences. */
    TASK_CHECK(expect_prepare_status("(a)\\1", 0, -3));
    TASK_CHECK(expect_prepare_status("(a)\\1b", 0, -3));

    /* Lookaround (forward and backward, positive and negative). */
    TASK_CHECK(expect_prepare_status("(?=a)b", 0, -3));
    TASK_CHECK(expect_prepare_status("(?!a)b", 0, -3));
    TASK_CHECK(expect_prepare_status("(?<=a)b", 0, -3));
    TASK_CHECK(expect_prepare_status("(?<!a)b", 0, -3));

    /* Named groups and host flags / inline options. */
    TASK_CHECK(expect_prepare_status("(?<n>a)", 0, -3));
    TASK_CHECK(expect_prepare_status("(?<name>ab)", 0, -3));
    TASK_CHECK(expect_prepare_status("(?i:a)", 0, -3));
    TASK_CHECK(expect_prepare_status("(?m:^a)", 0, -3));
    TASK_CHECK(expect_prepare_status("a", LRE_FLAG_IGNORECASE, -3));
    TASK_CHECK(expect_prepare_status("^a", LRE_FLAG_MULTILINE, -3));
    TASK_CHECK(expect_prepare_status("a", LRE_FLAG_UNICODE, -3));
    TASK_CHECK(expect_prepare_status("a", LRE_FLAG_DOTALL, -3));

    /* Finite counted-register loops. */
    TASK_CHECK(expect_prepare_status("a{2}", 0, -3));
    TASK_CHECK(expect_prepare_status("a{2,3}", 0, -3));
    TASK_CHECK(expect_prepare_status("a{1,1}", 0, -3));
    TASK_CHECK(expect_prepare_status("(ab){3}", 0, -3));

    /* Genuinely nullable quantified bodies. */
    TASK_CHECK(expect_prepare_status("(a?)*", 0, -3));
    TASK_CHECK(expect_prepare_status("(a*)*", 0, -3));
    TASK_CHECK(expect_prepare_status("()*", 0, -3));
    TASK_CHECK(expect_prepare_status("(a|)*", 0, -3));
    TASK_CHECK(expect_prepare_status("()?", 0, -3));
    TASK_CHECK(expect_prepare_status("(a?)?", 0, -3));
    TASK_CHECK(expect_prepare_status("(a|)?", 0, -3));
    TASK_CHECK(expect_prepare_status("(a?)+", 0, -3));
    TASK_CHECK(expect_prepare_status("((a|b)?)?", 0, -3));
    /* Split the literal so the source never contains the trigraph "??)". */
    TASK_CHECK(expect_prepare_status("(a?" "?)*", 0, -3));

    /* Word boundaries are outside the enumerated v1 surface. */
    TASK_CHECK(expect_prepare_status("a\\b", 0, -3));
    TASK_CHECK(expect_prepare_status("a\\B", 0, -3));

    /* Controls: required supported forms still prepare cleanly. */
    TASK_CHECK(expect_prepare_status("^(a+)+$", 0, 0));
    TASK_CHECK(expect_prepare_status("^(a|aa)+$", 0, 0));
    TASK_CHECK(expect_prepare_status("(a+?)(a*)", 0, 0));
    TASK_CHECK(expect_prepare_status("(ab|a)b", 0, 0));
    TASK_CHECK(expect_prepare_status("[^a-z0-9_]+", 0, 0));
    TASK_CHECK(expect_prepare_status("a{0,1}", 0, 0));
    TASK_CHECK(expect_prepare_status("a{1,}", 0, 0));
    TASK_CHECK(expect_prepare_status("(a|b){0,}", 0, 0));
    return 0;
}

static int case_unsupported_whole_bytecode_walk(void)
{
    /* The unsupported construct sits in a branch the subject never
     * reaches; prepare must still inspect the whole bytecode. */
    TASK_CHECK(expect_prepare_status("a|(?=b)", 0, -3));
    TASK_CHECK(expect_prepare_status("^(a+)+$|(a)\\1", 0, -3));
    TASK_CHECK(expect_prepare_status("(a|aa)+|(?<x>z)", 0, -3));
    TASK_CHECK(expect_prepare_status("a|b|c|(?:d|(?=e))", 0, -3));

    /* OOM status and unsupported status are distinct codes; a NULL
     * status pointer is not something the API is asked to handle here. */
    {
        TaskHost host;
        int status = -99;
        memset(&host, 0, sizeof(host));
        lre_linear_prepare((const uint8_t *)"", 0, &host, &status);
        TASK_CHECK(status == -3);
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* group lifecycle                                                     */
/* ------------------------------------------------------------------ */

static int case_lifecycle_release_source_bytecode(void)
{
    static const uint8_t aaaa[] = {'a', 'a', 'a', 'a'};
    static const uint8_t aaaa_bang[] = {'a', 'a', 'a', 'a', '!'};
    const char *pats[] = {"^(a+)+$", "^(a|aa)+$", "(ab|a)b", NULL};
    int pi;
    for (pi = 0; pats[pi]; ++pi) {
        char err[256];
        int blen, status = 0;
        uint8_t *bc = lre_compile(&blen, err, (int)sizeof(err), pats[pi],
                                  strlen(pats[pi]), 0, NULL);
        LRELinear *plan;
        uint8_t **cap;
        LRELinearStats st;
        int r;
        TASK_CHECK(bc != NULL);
        plan = lre_linear_prepare(bc, (size_t)blen, NULL, &status);
        TASK_CHECK(plan != NULL && status == 0);
        /* Release the compiler buffer immediately; the plan is owned. */
        free(bc);
        cap = (uint8_t **)calloc(8, sizeof(*cap));
        TASK_CHECK(cap != NULL);
        if (strcmp(pats[pi], "(ab|a)b") == 0) {
            static const uint8_t ab[] = {'a', 'b'};
            r = lre_linear_exec(plan, cap, ab, 0, 2, &st);
            TASK_CHECK(r == 1);
            TASK_CHECK(cap[3] - ab == 1);
        } else {
            r = lre_linear_exec(plan, cap, aaaa, 0, 4, &st);
            TASK_CHECK(r == 1);
            r = lre_linear_exec(plan, cap, aaaa_bang, 0, 5, &st);
            TASK_CHECK(r == 0 || strstr(pats[pi], "^") == NULL);
        }
        /* Plan still usable after exec and after source release: repeat
         * the pattern's matching subject. */
        if (strcmp(pats[pi], "(ab|a)b") == 0) {
            static const uint8_t ab_reuse[] = {'a', 'b'};
            r = lre_linear_exec(plan, cap, ab_reuse, 0, 2, &st);
            TASK_CHECK(r == 1);
            TASK_CHECK(cap[3] - ab_reuse == 1);
        } else {
            r = lre_linear_exec(plan, cap, aaaa, 0, 4, &st);
            TASK_CHECK(r == 1);
        }
        free(cap);
        lre_linear_free(plan);
    }
    return 0;
}

static int case_lifecycle_interleave_texts(void)
{
    char err[256];
    int blen, status;
    uint8_t *bc = lre_compile(&blen, err, (int)sizeof(err), "(a|aa)+",
                              7, 0, NULL);
    LRELinear *plan;
    uint8_t **cap = (uint8_t **)calloc(8, sizeof(*cap));
    uint8_t **sync = (uint8_t **)calloc(8, sizeof(*sync));
    LRELinearStats st;
    static const struct { const uint8_t *s; int len; long g1s, g1e; } seq[] = {
        {(const uint8_t *)"aaaa", 4, 3, 4},
        {(const uint8_t *)"aa", 2, 1, 2},
        {(const uint8_t *)"aaaaaa", 6, 5, 6},
        {(const uint8_t *)"a", 1, 0, 1},
        {(const uint8_t *)"aaaaaaaa", 8, 7, 8},
        {NULL, 0, 0, 0}
    };
    int i;
    TASK_CHECK(bc != NULL && cap != NULL && sync != NULL);
    plan = lre_linear_prepare(bc, (size_t)blen, NULL, &status);
    TASK_CHECK(plan != NULL && status == 0);
    for (i = 0; seq[i].s; ++i) {
        int rl = lre_linear_exec(plan, cap, seq[i].s, 0, seq[i].len, &st);
        int ro = lre_exec(sync, bc, seq[i].s, 0, seq[i].len, 0, NULL);
        TASK_CHECK(rl == 1 && ro == 1);
        TASK_CHECK(cap[0] - seq[i].s == 0);
        TASK_CHECK(cap[1] - seq[i].s == seq[i].len);
        TASK_CHECK(cap[2] - seq[i].s == seq[i].g1s);
        TASK_CHECK(cap[3] - seq[i].s == seq[i].g1e);
        TASK_CHECK((sync[2] - seq[i].s) == seq[i].g1s);
        TASK_CHECK((sync[3] - seq[i].s) == seq[i].g1e);
        /* Repeat the same text: no residual state from the previous one. */
        {
            uint8_t **cap2 = (uint8_t **)calloc(8, sizeof(*cap2));
            LRELinearStats st2;
            int rr = lre_linear_exec(plan, cap2, seq[i].s, 0, seq[i].len, &st2);
            TASK_CHECK(rr == 1);
            TASK_CHECK(cap2[3] - seq[i].s == seq[i].g1e);
            free(cap2);
        }
    }
    free(cap);
    free(sync);
    lre_linear_free(plan);
    free(bc);
    return 0;
}

static int case_lifecycle_host_errors_and_reuse(void)
{
    uint8_t *longbad = (uint8_t *)malloc(3001);
    TaskHost h;
    char err[256];
    int blen, status;
    uint8_t *bc;
    LRELinear *plan;
    uint8_t **cap;
    LRELinearStats st;

    TASK_CHECK(longbad != NULL);
    memset(longbad, 'a', 3000);
    longbad[3000] = '!';

    /* Prepare-time allocation failure is reported as -1, distinct from
     * the -3 unsupported code. */
    {
        TaskHost failh;
        int st2 = 0;
        memset(&failh, 0, sizeof(failh));
        failh.fail_at = 1; /* the very first plan allocation fails */
        bc = lre_compile(&blen, err, (int)sizeof(err), "^(a+)+$", 7, 0, NULL);
        TASK_CHECK(bc != NULL);
        plan = lre_linear_prepare(bc, (size_t)blen, &failh, &st2);
        TASK_CHECK(plan == NULL && st2 == -1);
        free(bc);
    }

    /* Healthy plan with a TaskHost that can later inject exec OOM. */
    memset(&h, 0, sizeof(h));
    bc = lre_compile(&blen, err, (int)sizeof(err), "^(a+)+$", 7, 0, &h);
    TASK_CHECK(bc != NULL);
    plan = lre_linear_prepare(bc, (size_t)blen, &h, &status);
    TASK_CHECK(plan != NULL && status == 0);
    cap = (uint8_t **)calloc(8, sizeof(*cap));
    TASK_CHECK(cap != NULL);

    /* Inject failure at the next host allocation (first exec layer). */
    h.fail_at = h.alloc_attempts + 1;
    {
        int r = lre_linear_exec(plan, cap, longbad, 0, 3001, &st);
        TASK_CHECK(r == -1);
    }
    /* Clear the injection: the same plan must work again. */
    h.fail_at = 0;
    memset(cap, 0, 8 * sizeof(*cap));
    {
        int r = lre_linear_exec(plan, cap, longbad, 0, 3001, &st);
        TASK_CHECK(r == 0); /* a^3000! rejected by ^(a+)+$ */
        TASK_CHECK(st.state_visits > 0);
    }

    /* Timeout callback aborts the linear run with -2; after clearing the
     * stop flag the plan executes normally again. */
    h.stop = 1;
    {
        int r = lre_linear_exec(plan, cap, longbad, 0, 3001, &st);
        TASK_CHECK(r == -2);
        TASK_CHECK(h.timeout_polls > 0);
    }
    h.stop = 0;
    {
        int r = lre_linear_exec(plan, cap, longbad, 0, 3001, &st);
        TASK_CHECK(r == 0);
    }

    free(cap);
    lre_linear_free(plan);
    lre_realloc(&h, bc, 0);
    free(longbad);

    /* A plan used after a failed prepare path is independent: a fresh
     * healthy prepare+exec still succeeds. */
    TASK_CHECK(expect_prepare_status("^(a|aa)+$", 0, 0));
    return 0;
}

static int case_lifecycle_two_plans_and_free(void)
{
    static const uint8_t aaaa[] = {'a', 'a', 'a', 'a'};
    char err[256];
    int len1, len2, status;
    uint8_t *b1 = lre_compile(&len1, err, (int)sizeof(err), "(a+)+", 5, 0, NULL);
    uint8_t *b2 = lre_compile(&len2, err, (int)sizeof(err), "(a|aa)+", 7, 0, NULL);
    LRELinear *q1, *q2;
    uint8_t **cap = (uint8_t **)calloc(8, sizeof(*cap));
    LRELinearStats st;
    TASK_CHECK(b1 != NULL && b2 != NULL && cap != NULL);

    q1 = lre_linear_prepare(b1, (size_t)len1, NULL, &status);
    q2 = lre_linear_prepare(b2, (size_t)len2, NULL, &status);
    TASK_CHECK(q1 != NULL && q2 != NULL && status == 0);

    TASK_CHECK(lre_linear_exec(q1, cap, aaaa, 0, 4, &st) == 1);
    TASK_CHECK(cap[3] - aaaa == 4);
    TASK_CHECK(lre_linear_exec(q2, cap, aaaa, 0, 4, &st) == 1);
    TASK_CHECK(cap[3] - aaaa == 4);

    /* Releasing one plan leaves the other fully usable. */
    lre_linear_free(q1);
    TASK_CHECK(lre_linear_exec(q2, cap, aaaa, 0, 4, &st) == 1);
    TASK_CHECK(cap[2] - aaaa == 3);
    TASK_CHECK(cap[3] - aaaa == 4);
    lre_linear_free(q2);

    /* Releasing the source bytecode after prepare is safe even when the
     * plans are already gone. */
    free(cap);
    free(b1);
    free(b2);
    lre_linear_free(NULL);
    return 0;
}

/* ------------------------------------------------------------------ */
/* task table (driver.c supplies main)                                 */
/* ------------------------------------------------------------------ */

const struct task_case task_cases[] = {
    {"priority", "flagship_expectations",       case_priority_flagship},
    {"priority", "order_lazy_capture_reset",    case_priority_order_lazy_reset},
    {"priority", "empty_nul_cindex",            case_priority_empty_nul_cindex},
    {"priority", "differential_matrix",         case_priority_differential_matrix},
    {"bounds",   "long_redos_stats",            case_bounds_long_redos_stats},
    {"bounds",   "api_validation",              case_bounds_api_validation},
    {"unsupported", "structures",               case_unsupported_structures},
    {"unsupported", "whole_bytecode_walk",      case_unsupported_whole_bytecode_walk},
    {"lifecycle", "release_source_bytecode",    case_lifecycle_release_source_bytecode},
    {"lifecycle", "interleave_texts",           case_lifecycle_interleave_texts},
    {"lifecycle", "host_errors_and_reuse",      case_lifecycle_host_errors_and_reuse},
    {"lifecycle", "two_plans_and_free",         case_lifecycle_two_plans_and_free},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

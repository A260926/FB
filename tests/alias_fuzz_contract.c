/* tests/alias_fuzz_contract.c - contract tests for the alias fuzzing tool.
 *
 * Registered through task_support/check.h in four groups: versions, aliases,
 * isolation, reduction.  Faults are injected only through the documented
 * after_op seam, and always after the genuine mp_add/mp_sub/mp_mul/mp_div
 * call has run, so a passing test proves the tool detected a deliberately
 * planted arithmetic/signal fault rather than a build or timeout artifact. */

#include "tools/alias_fuzz/af.h"
#include "tools/alias_fuzz/af_internal.h"
#include "task_support/check.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>

/* ---------------- shared helpers ---------------- */

static af_options opts_with(af_observer cb, void *user, size_t cands, unsigned ms)
{
    af_options o;
    o.max_nodes = 4096;
    o.max_candidates = cands;
    o.timeout_ms = ms;
    o.after_op = cb;
    o.user = user;
    return o;
}

/* Fault modes, selected per replay through the user pointer. */
enum { FM_BUMP = 1, FM_NEGATE = 2, FM_SIGNAL = 3, FM_HANG = 4,
       FM_BUMP_R = 5, FM_TWO_SITES = 6 };

typedef struct {
    uint64_t node;
    int      mode;
    int      mark_fd;   /* receives one byte every time the seam runs */
    uint64_t second;    /* second corrupted node for FM_TWO_SITES */
} fault_cfg;

static void fault_observer(const af_op_info *info, mp_int *r1, mp_int *r2, void *user)
{
    fault_cfg *c = (fault_cfg *)user;
    if (c->mark_fd >= 0) (void)write(c->mark_fd, "x", 1);

    if (c->mode == FM_TWO_SITES) {
        if ((info->node != c->node) && (info->node != c->second)) return;
    } else if (info->node != c->node) {
        return;
    }

    switch (c->mode) {
        case FM_BUMP:
            (void)mp_add_d(r1, 1u, r1);
            break;
        case FM_NEGATE:
            (void)mp_neg(r1, r1);
            break;
        case FM_SIGNAL:
            raise(SIGUSR1);
            break;
        case FM_HANG:
            for (;;) {
                struct timespec ts = { 1, 0 };
                nanosleep(&ts, NULL);
            }
            break;
        case FM_BUMP_R:
            if (r2 != NULL) (void)mp_add_d(r2, 1u, r2);
            break;
        case FM_TWO_SITES:
            (void)mp_add_d(r1, 1u, r1);
            break;
        default:
            break;
    }
}

static int mark_pipe(int fds[2])
{
    if (pipe(fds) != 0) return -1;
    if (fcntl(fds[0], F_SETFL, O_NONBLOCK) != 0) return -1;
    return 0;
}

static int mark_drained(int fd)
{
    char b[64];
    int total = 0;
    for (;;) {
        ssize_t k = read(fd, b, sizeof(b));
        if (k > 0) { total += (int)k; continue; }
        break;
    }
    return total;
}

/* A legal multi-node trace covering in-place arithmetic and a div whose
 * quotient and remainder occupy fresh slots.  Slot liveness is explicit:
 * node 4 overwrites slot 0 (1.v dies), node 5 overwrites slot 1 (2.v dies),
 * and no later reference reads a dead version. */
static const char *TRACE_MAIN =
    "set 1 0 1000000000000000000\n"   /* multi-limb positive, slot 0 */
    "set 2 1 -37\n"                   /* slot 1 */
    "set 3 2 123456789\n"             /* slot 2 */
    "add 4 0 1.v 3.v\n"               /* in-place slot 0, aliases A */
    "mul 5 1 2.v 3.v\n"               /* in-place slot 1, aliases A */
    "sub 6 3 4.v 5.v\n"               /* slot 3 */
    "div 7 6 7 4.v 5.v\n"             /* q slot 6, r slot 7 */
    "add 8 8 7.q 7.r\n"               /* slot 8 */
    "add 9 9 8.v 6.v\n";              /* slot 9, kept in model range */

/* ================= versions group ================= */

static int t_version_basic_clean(void)
{
    af_options o = opts_with(NULL, NULL, 100, 1000);
    af_result r;
    TASK_CHECK(af_replay(TRACE_MAIN, strlen(TRACE_MAIN), &o, &r) == 0);
    TASK_CHECK(r.status == AF_CLEAN);
    TASK_CHECK(r.checked_nodes == 9);
    return 0;
}

static int t_stale_ref_is_invalid(void)
{
    /* node 2 overwrites slot 0, so 1.v is no longer live when node 3 reads it */
    const char *t =
        "set 1 0 5\n"
        "set 2 0 6\n"
        "add 3 1 1.v 2.v\n";
    af_options o = opts_with(NULL, NULL, 100, 1000);
    af_result r;
    TASK_CHECK(af_replay(t, strlen(t), &o, &r) == 0);
    TASK_CHECK(r.status == AF_INVALID);
    return 0;
}

static int t_wrong_role_is_invalid(void)
{
    const char *t =
        "set 1 0 9\n"
        "set 2 1 3\n"
        "add 3 2 1.q 2.v\n";            /* node 1 never published a q role */
    af_options o = opts_with(NULL, NULL, 100, 1000);
    af_result r;
    TASK_CHECK(af_replay(t, strlen(t), &o, &r) == 0);
    TASK_CHECK(r.status == AF_INVALID);

    /* a .v reference at a div node is equally invalid */
    const char *t2 =
        "set 1 0 19\n"
        "set 2 1 3\n"
        "div 3 2 4 1.v 2.v\n"
        "add 4 5 3.v 1.v\n";
    TASK_CHECK(af_replay(t2, strlen(t2), &o, &r) == 0);
    TASK_CHECK(r.status == AF_INVALID);
    return 0;
}

/* Deleting node 2 below would leave 2.v dangling; the model must not rebind
 * slot 0's reader to the older node 1 value. */
static int t_no_silent_rebind_after_delete(void)
{
    const char *full =
        "set 1 0 10\n"
        "set 2 0 20\n"
        "add 3 1 2.v 2.v\n";
    const char *deleted =
        "set 1 0 10\n"
        "add 3 1 2.v 2.v\n";
    af_options o = opts_with(NULL, NULL, 100, 1000);
    af_result r;
    TASK_CHECK(af_replay(full, strlen(full), &o, &r) == 0);
    TASK_CHECK(r.status == AF_CLEAN);
    TASK_CHECK(af_replay(deleted, strlen(deleted), &o, &r) == 0);
    TASK_CHECK(r.status == AF_INVALID);
    return 0;
}

/* Generator determinism and the structural coverage promised by the spec:
 * fixed PRNG output for (seed, nodes), legal traces spanning every operation,
 * both signs, magnitudes above 2^60, both division cross-cover patterns and
 * non-aliased outputs. */
static int t_generator_deterministic_and_covering(void)
{
    static const uint64_t seeds[4] = { 1, 2, 3, 7 };
    int seen_op[5] = {0};
    int seen_neg = 0, seen_big = 0, seen_q_alias = 0, seen_r_alias = 0;
    int seen_nonalias = 0;
    size_t k;

    for (k = 0; k < 4; ++k) {
        char *a = NULL, *b = NULL;
        size_t na = 0, nb = 0;
        af_trace tr = {0};
        size_t i;
        TASK_CHECK(af_generate(seeds[k], 64, &a, &na) == 0);
        TASK_CHECK(af_generate(seeds[k], 64, &b, &nb) == 0);
        TASK_CHECK(na == nb && memcmp(a, b, na) == 0);   /* byte-identical */
        af_free(b);

        TASK_CHECK(af_parse(a, na, &tr) == 0);
        TASK_CHECK(tr.count == 64);
        TASK_CHECK(af_model_check(&tr) == 0);            /* every node legal */

        for (i = 0; i < tr.count; ++i) {
            const af_node *n = &tr.items[i];
            int64_t v = n->out1;
            uint64_t mag = (v < 0) ? (uint64_t)(-v) : (uint64_t)v;
            seen_op[n->op] = 1;
            if (v < 0) seen_neg = 1;
            if (mag > (UINT64_C(1) << 60)) seen_big = 1;
            if (n->op == AF_DIV) {
                if (n->alias_mask & 0x3u) seen_q_alias = 1;
                if (n->alias_mask & 0xcu) seen_r_alias = 1;
            }
            if (n->op != AF_SET && n->alias_mask == 0u) seen_nonalias = 1;
        }
        af_trace_free(&tr);
        af_free(a);
    }

    TASK_CHECK(seen_op[AF_SET] && seen_op[AF_ADD] && seen_op[AF_SUB] &&
               seen_op[AF_MUL] && seen_op[AF_DIV]);
    TASK_CHECK(seen_neg);
    TASK_CHECK(seen_big);
    TASK_CHECK(seen_q_alias && seen_r_alias);
    TASK_CHECK(seen_nonalias);

    /* supported range and illegal counts */
    {
        char *p = NULL; size_t pn = 0;
        TASK_CHECK(af_generate(0, 1, &p, &pn) == 0); af_free(p); p = NULL;
        TASK_CHECK(af_generate(0, 4096, &p, &pn) == 0); af_free(p);
        TASK_CHECK(af_generate(0, 0, &p, &pn) != 0);
        TASK_CHECK(af_generate(0, 4097, &p, &pn) != 0);
    }
    return 0;
}

/* ================= aliases group ================= */

static int t_in_place_and_div_aliases_clean(void)
{
    /* every arithmetic output overwrites an operand slot; the two divs cover
     * q-aliases-A/r-aliases-B and the crossed pattern.  Values stay small
     * enough that chained multiplication remains inside the model range. */
    const char *t =
        "set 1 0 555\n"
        "set 2 1 -7\n"
        "add 3 0 1.v 2.v\n"             /* slot 0 = 548, dst aliases A */
        "sub 4 1 2.v 3.v\n"             /* slot 1 = -555, dst aliases A */
        "set 5 2 13\n"                  /* slot 2 = 13 */
        "mul 6 0 3.v 4.v\n"             /* slot 0 = -304140, dst aliases A */
        "div 7 0 2 6.v 5.v\n"           /* q->slot0 aliases A, r->slot2 aliases B */
        "div 8 2 0 7.r 7.q\n";          /* q->slot2 aliases A, r->slot0 aliases B */
    af_options o = opts_with(NULL, NULL, 100, 1000);
    af_result r;
    TASK_CHECK(af_replay(t, strlen(t), &o, &r) == 0);
    TASK_CHECK(r.status == AF_CLEAN);
    TASK_CHECK(r.checked_nodes == 8);
    return 0;
}

/* Two different corruptions at the same node produce different wrong values,
 * but the identity fingerprint is identical: the message/value is not part
 * of fault identity. */
static int t_same_site_two_messages_same_fingerprint(void)
{
    fault_cfg c1 = { 8, FM_BUMP, -1, 0 };
    fault_cfg c2 = { 8, FM_NEGATE, -1, 0 };
    af_options o1 = opts_with(fault_observer, &c1, 100, 1000);
    af_options o2 = opts_with(fault_observer, &c2, 100, 1000);
    af_result r1, r2;

    TASK_CHECK(af_replay(TRACE_MAIN, strlen(TRACE_MAIN), &o1, &r1) == 0);
    TASK_CHECK(r1.status == AF_MISMATCH);
    TASK_CHECK(r1.node == 8);
    TASK_CHECK(r1.op == AF_ADD);
    TASK_CHECK(r1.role == 1);

    TASK_CHECK(af_replay(TRACE_MAIN, strlen(TRACE_MAIN), &o2, &r2) == 0);
    TASK_CHECK(r2.status == r1.status);
    TASK_CHECK(r2.node == r1.node);
    TASK_CHECK(r2.op == r1.op);
    TASK_CHECK(r2.role == r1.role);
    TASK_CHECK(r2.alias_mask == r1.alias_mask);
    TASK_CHECK(r2.signal == 0 && r1.signal == 0);
    return 0;
}

static int t_remainder_role_two_mismatch(void)
{
    fault_cfg c = { 7, FM_BUMP_R, -1, 0 };
    af_options o = opts_with(fault_observer, &c, 100, 1000);
    af_result r;
    TASK_CHECK(af_replay(TRACE_MAIN, strlen(TRACE_MAIN), &o, &r) == 0);
    TASK_CHECK(r.status == AF_MISMATCH);
    TASK_CHECK(r.node == 7);
    TASK_CHECK(r.op == AF_DIV);
    TASK_CHECK(r.role == 2);           /* remainder, checked after quotient */
    return 0;
}

static int t_negative_quotient_remainder(void)
{
    /* negative dividend, positive divisor: truncated q and dividend-signed r */
    const char *t =
        "set 1 0 -1234567890123\n"
        "set 2 1 1009\n"
        "div 3 2 3 1.v 2.v\n"
        "sub 4 4 1.v 2.v\n";            /* keep a second live consumer */
    af_options o = opts_with(NULL, NULL, 100, 1000);
    af_result r;
    TASK_CHECK(af_replay(t, strlen(t), &o, &r) == 0);
    TASK_CHECK(r.status == AF_CLEAN);

    /* and the opposite sign pair, including q/r reuse as operands */
    const char *t2 =
        "set 1 0 987654321\n"
        "set 2 1 -321\n"
        "div 3 2 3 1.v 2.v\n"
        "add 4 5 3.q 3.r\n";
    TASK_CHECK(af_replay(t2, strlen(t2), &o, &r) == 0);
    TASK_CHECK(r.status == AF_CLEAN);
    return 0;
}

/* ================= isolation group ================= */

static int t_signal_classified_with_site(void)
{
    fault_cfg c = { 6, FM_SIGNAL, -1, 0 };
    af_options o = opts_with(fault_observer, &c, 100, 1000);
    af_result r;
    TASK_CHECK(af_replay(TRACE_MAIN, strlen(TRACE_MAIN), &o, &r) == 0);
    TASK_CHECK(r.status == AF_SIGNAL);
    TASK_CHECK(r.signal == SIGUSR1);
    TASK_CHECK(r.node == 6);           /* last started op, not guessed at exit */
    TASK_CHECK(r.op == AF_SUB);
    TASK_CHECK(r.role == 0);
    return 0;
}

static int t_timeout_classified_role_zero(void)
{
    fault_cfg c = { 5, FM_HANG, -1, 0 };
    af_options o = opts_with(fault_observer, &c, 100, 120);
    af_result r;
    TASK_CHECK(af_replay(TRACE_MAIN, strlen(TRACE_MAIN), &o, &r) == 0);
    TASK_CHECK(r.status == AF_TIMEOUT);
    TASK_CHECK(r.role == 0);
    TASK_CHECK(r.signal == 0);
    TASK_CHECK(r.node == 5);
    TASK_CHECK(r.op == AF_MUL);
    return 0;
}

/* A fault run must leave no shared state: the same trace replayed without the
 * seam is clean in a fresh child process. */
static int t_clean_rerun_after_fault(void)
{
    fault_cfg c = { 4, FM_BUMP, -1, 0 };
    af_options bad = opts_with(fault_observer, &c, 100, 1000);
    af_options good = opts_with(NULL, NULL, 100, 1000);
    af_result r;

    TASK_CHECK(af_replay(TRACE_MAIN, strlen(TRACE_MAIN), &bad, &r) == 0);
    TASK_CHECK(r.status == AF_MISMATCH);
    TASK_CHECK(af_replay(TRACE_MAIN, strlen(TRACE_MAIN), &bad, &r) == 0);
    TASK_CHECK(r.status == AF_MISMATCH);
    TASK_CHECK(af_replay(TRACE_MAIN, strlen(TRACE_MAIN), &good, &r) == 0);
    TASK_CHECK(r.status == AF_CLEAN);
    TASK_CHECK(r.checked_nodes == 9);
    return 0;
}

/* Invalid traces never reach production execution: the seam is not called. */
static int t_invalid_never_executes(void)
{
    int fds[2];
    fault_cfg c = { 3, FM_BUMP, -1, 0 };
    af_options o;
    af_result r;
    const char *bad =
        "set 1 0 5\n"
        "set 2 0 6\n"
        "add 3 1 1.v 2.v\n";
    TASK_CHECK(mark_pipe(fds) == 0);
    c.mark_fd = fds[1];
    o = opts_with(fault_observer, &c, 100, 1000);

    TASK_CHECK(af_replay(bad, strlen(bad), &o, &r) == 0);
    TASK_CHECK(r.status == AF_INVALID);
    TASK_CHECK(mark_drained(fds[0]) == 0);   /* seam never ran */
    close(fds[0]); close(fds[1]);

    /* sanity: the same seam on a valid trace does fire */
    TASK_CHECK(mark_pipe(fds) == 0);
    c.mark_fd = fds[1];
    o = opts_with(fault_observer, &c, 100, 1000);
    TASK_CHECK(af_replay(TRACE_MAIN, strlen(TRACE_MAIN), &o, &r) == 0);
    TASK_CHECK(r.status == AF_MISMATCH);
    TASK_CHECK(mark_drained(fds[0]) > 0);
    close(fds[0]); close(fds[1]);
    return 0;
}

/* ================= reduction group ================= */

static int t_minimize_deletes_surrounding_nodes(void)
{
    fault_cfg c = { 8, FM_BUMP, -1, 0 };
    af_options o = opts_with(fault_observer, &c, 10000, 1000);
    af_result r;
    char *out = NULL;
    size_t out_len = 0;

    TASK_CHECK(af_minimize(TRACE_MAIN, strlen(TRACE_MAIN), &o,
                           &out, &out_len, &r) == 0);
    TASK_CHECK(r.status == AF_MISMATCH);
    TASK_CHECK(r.node == 8);
    TASK_CHECK(r.op == AF_ADD);
    TASK_CHECK(r.role == 1);
    TASK_CHECK(r.minimal == 1);
    TASK_CHECK(out_len < strlen(TRACE_MAIN));

    /* the saved witness replays the identical fingerprint */
    {
        af_result r2;
        TASK_CHECK(af_replay(out, out_len, &o, &r2) == 0);
        TASK_CHECK(r2.status == r.status);
        TASK_CHECK(r2.node == r.node);
        TASK_CHECK(r2.op == r.op);
        TASK_CHECK(r2.role == r.role);
        TASK_CHECK(r2.alias_mask == r.alias_mask);
    }
    af_free(out);
    return 0;
}

static int t_minimize_shrinks_literal(void)
{
    const char *t =
        "set 1 0 444444444\n"
        "set 2 1 3\n"
        "add 3 2 1.v 2.v\n";           /* relative corruption survives shrink */
    fault_cfg c = { 3, FM_BUMP, -1, 0 };
    af_options o = opts_with(fault_observer, &c, 10000, 1000);
    af_result r;
    char *out = NULL;
    size_t out_len = 0;

    TASK_CHECK(af_minimize(t, strlen(t), &o, &out, &out_len, &r) == 0);
    TASK_CHECK(r.status == AF_MISMATCH && r.node == 3);
    TASK_CHECK(r.minimal == 1);
    TASK_CHECK(strstr(out, "444444444") == NULL);   /* literal was replaced */
    TASK_CHECK(strstr(out, "set 1 0 ") != NULL);
    af_free(out);
    return 0;
}

/* A later, different fault must not substitute for the original witness when
 * the original failing node is deleted: that candidate fails identity. */
static int t_second_error_rejected_as_substitute(void)
{
    /* Node 4's output is never referenced, so deleting it stays model-valid;
     * the surviving trace then first fails at node 8, a different node. */
    const char *t =
        "set 1 0 100\n"
        "set 2 1 20\n"
        "set 3 2 3\n"
        "add 4 3 1.v 2.v\n"            /* first fault site */
        "add 5 4 1.v 2.v\n"
        "mul 6 5 5.v 3.v\n"
        "div 7 6 7 5.v 2.v\n"
        "add 8 8 7.q 3.v\n";           /* second fault site */
    const char *without4 =
        "set 1 0 100\n"
        "set 2 1 20\n"
        "set 3 2 3\n"
        "add 5 4 1.v 2.v\n"
        "mul 6 5 5.v 3.v\n"
        "div 7 6 7 5.v 2.v\n"
        "add 8 8 7.q 3.v\n";
    fault_cfg c = { 4, FM_TWO_SITES, -1, 0 };
    c.second = 8;
    af_options o = opts_with(fault_observer, &c, 10000, 1000);
    af_result r;
    char *out = NULL;
    size_t out_len = 0;

    TASK_CHECK(af_minimize(t, strlen(t), &o, &out, &out_len, &r) == 0);
    TASK_CHECK(r.node == 4);                       /* first failure kept */
    TASK_CHECK(r.status == AF_MISMATCH);

    /* The structurally valid deletion moves the first failure to node 8;
     * the different fingerprint must have been rejected. */
    {
        af_result r2;
        TASK_CHECK(af_replay(without4, strlen(without4), &o, &r2) == 0);
        TASK_CHECK(r2.status == AF_MISMATCH);
        TASK_CHECK(r2.node == 8);
        TASK_CHECK(r2.node != r.node);
    }
    af_free(out);
    return 0;
}

/* A crash turning into a timeout is a different category: timeouts cannot
 * stand in for a signal witness, and timeout/internal targets are rejected. */
static int t_signal_vs_timeout_distinct_and_unreducible(void)
{
    fault_cfg sig = { 6, FM_SIGNAL, -1, 0 };
    fault_cfg hang = { 6, FM_HANG, -1, 0 };
    af_options osig = opts_with(fault_observer, &sig, 100, 1000);
    af_options ohang = opts_with(fault_observer, &hang, 100, 120);
    af_result rsig, rhang;
    char *out = NULL;
    size_t out_len = 0;

    TASK_CHECK(af_replay(TRACE_MAIN, strlen(TRACE_MAIN), &osig, &rsig) == 0);
    TASK_CHECK(rsig.status == AF_SIGNAL && rsig.node == 6);
    TASK_CHECK(af_replay(TRACE_MAIN, strlen(TRACE_MAIN), &ohang, &rhang) == 0);
    TASK_CHECK(rhang.status == AF_TIMEOUT && rhang.node == 6);
    TASK_CHECK(rhang.status != rsig.status);     /* same site, other category */

    TASK_CHECK(af_minimize(TRACE_MAIN, strlen(TRACE_MAIN), &ohang,
                           &out, &out_len, &rhang) != 0);
    TASK_CHECK(out == NULL && out_len == 0);
    return 0;
}

static int t_budget_exhausted_keeps_replayable_witness(void)
{
    fault_cfg c = { 9, FM_BUMP, -1, 0 };
    af_options o = opts_with(fault_observer, &c, 3, 1000);  /* tiny budget */
    af_result r;
    char *out = NULL;
    size_t out_len = 0;

    TASK_CHECK(af_minimize(TRACE_MAIN, strlen(TRACE_MAIN), &o,
                           &out, &out_len, &r) == 0);
    TASK_CHECK(r.minimal == 0);                   /* explicitly unfinished */
    TASK_CHECK(r.status == AF_MISMATCH);
    TASK_CHECK(r.node == 9);
    {
        af_result r2;
        TASK_CHECK(af_replay(out, out_len, &o, &r2) == 0);
        TASK_CHECK(r2.status == AF_MISMATCH && r2.node == 9);
    }
    af_free(out);
    return 0;
}

static int t_invalid_and_clean_targets_return_copy(void)
{
    const char *bad =
        "set 1 0 5\n"
        "set 2 0 6\n"
        "add 3 1 1.v 2.v\n";
    af_options o = opts_with(NULL, NULL, 100, 1000);
    af_result r;
    char *out = NULL;
    size_t out_len = 0;

    TASK_CHECK(af_minimize(bad, strlen(bad), &o, &out, &out_len, &r) == 0);
    TASK_CHECK(r.status == AF_INVALID);
    TASK_CHECK(r.minimal == 0);
    TASK_CHECK(out != NULL && out_len == strlen(bad));
    af_free(out);

    out = NULL; out_len = 0;
    TASK_CHECK(af_minimize(TRACE_MAIN, strlen(TRACE_MAIN), &o,
                           &out, &out_len, &r) == 0);
    TASK_CHECK(r.status == AF_CLEAN);
    TASK_CHECK(r.minimal == 0);
    TASK_CHECK(out != NULL && out_len > 0);
    af_free(out);
    return 0;
}

/* Survivors keep their original node identities: no renumbering, no rewritten
 * references. */
static int t_node_identities_preserved(void)
{
    fault_cfg c = { 8, FM_BUMP, -1, 0 };
    af_options o = opts_with(fault_observer, &c, 10000, 1000);
    af_result r;
    char *out = NULL;
    size_t out_len = 0;
    unsigned long long ids[16];
    size_t nids = 0;
    char *p;

    TASK_CHECK(af_minimize(TRACE_MAIN, strlen(TRACE_MAIN), &o,
                           &out, &out_len, &r) == 0);
    TASK_CHECK(r.minimal == 1);

    for (p = out; *p != '\0'; ) {
        while (*p != '\0' && *p != '\n') ++p;
        if (*p == '\n') ++p;
        /* next token is opcode; skip it, then read the id token */
        while (*p == ' ' || *p == '\t') ++p;
        if (*p == '\0' || *p == '#') continue;
        while (*p != ' ' && *p != '\0') ++p;
        while (*p == ' ') ++p;
        if ((*p >= '0') && (*p <= '9') && (nids < 16))
            ids[nids++] = strtoull(p, NULL, 10);
    }
    TASK_CHECK(nids >= 2);
    {
        size_t i;
        int all_original = 1;
        for (i = 0; i < nids; ++i) {
            if ((ids[i] < 1) || (ids[i] > 9)) all_original = 0;
        }
        TASK_CHECK(all_original);
        /* ascending order retained */
        for (i = 1; i < nids; ++i) TASK_CHECK(ids[i - 1] < ids[i]);
        TASK_CHECK(ids[nids - 1] == 8);   /* witness node survived */
    }
    af_free(out);
    return 0;
}

/* ---------------- registration ---------------- */

const struct task_case task_cases[] = {
    { "versions",  "basic_clean",                 t_version_basic_clean },
    { "versions",  "stale_ref_invalid",           t_stale_ref_is_invalid },
    { "versions",  "wrong_role_invalid",          t_wrong_role_is_invalid },
    { "versions",  "no_rebind_after_delete",      t_no_silent_rebind_after_delete },
    { "versions",  "generator_deterministic",     t_generator_deterministic_and_covering },

    { "aliases",   "in_place_and_div_clean",      t_in_place_and_div_aliases_clean },
    { "aliases",   "same_site_two_messages",      t_same_site_two_messages_same_fingerprint },
    { "aliases",   "remainder_role_mismatch",     t_remainder_role_two_mismatch },
    { "aliases",   "negative_quotient_remainder", t_negative_quotient_remainder },

    { "isolation", "signal_classified",           t_signal_classified_with_site },
    { "isolation", "timeout_classified",          t_timeout_classified_role_zero },
    { "isolation", "clean_rerun_after_fault",     t_clean_rerun_after_fault },
    { "isolation", "invalid_never_executes",      t_invalid_never_executes },

    { "reduction", "deletes_surrounding_nodes",   t_minimize_deletes_surrounding_nodes },
    { "reduction", "shrinks_literal",             t_minimize_shrinks_literal },
    { "reduction", "second_error_rejected",       t_second_error_rejected_as_substitute },
    { "reduction", "signal_vs_timeout_distinct",  t_signal_vs_timeout_distinct_and_unreducible },
    { "reduction", "budget_exhausted_witness",    t_budget_exhausted_keeps_replayable_witness },
    { "reduction", "invalid_clean_copy",          t_invalid_and_clean_targets_return_copy },
    { "reduction", "identities_preserved",        t_node_identities_preserved },
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

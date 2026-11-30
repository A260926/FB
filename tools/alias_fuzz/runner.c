/* runner.c - production replay against the real LibTomMath arithmetic, run
 * inside a forked child with bounded pipe IPC.  The parent classifies clean
 * runs, numeric mismatches, signal deaths, timeouts and invalid traces
 * separately, and always reaps the child. */

#include "af_internal.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <poll.h>
#include <sys/wait.h>
#include <sys/types.h>

/* ---------------- bounded result initialization ---------------- */

static void result_init(af_result *r)
{
    memset(r, 0, sizeof(*r));
    r->status = AF_INTERNAL;
    r->node = 0;
    r->op = AF_SET;
    r->role = 0;
    r->alias_mask = 0;
    r->signal = 0;
    r->checked_nodes = 0;
    r->candidates = 0;
    r->minimal = 0;
}

/* ---------------- IPC message ---------------- */

#define AF_MAGIC   0x41464d53u  /* "AFMS" */
#define AF_K_START 1u
#define AF_K_FINAL 2u

typedef struct {
    uint32_t magic;
    uint32_t kind;
    uint64_t node;
    int32_t  op;
    uint32_t alias_mask;
    int32_t  status;
    int32_t  role;
    int32_t  signal_no;
    uint64_t checked;
} af_msg;

/* ---------------- bounded mp_int inspection ---------------- */

/* Extract the value of a into *out only when its magnitude fits the model
 * range [-(2^62-1), 2^62-1]; any high bits beyond that are a numeric
 * deviation rather than a quietly truncated value. */
static int bounded_get(const mp_int *a, int64_t *out)
{
    uint64_t mag;
    if (mp_count_bits(a) > 62) return -1;
    mag = mp_get_mag_u64(a);
    if (mag > (uint64_t)AF_LIMIT) return -1;
    *out = mp_isneg(a) ? -(int64_t)mag : (int64_t)mag;
    return 0;
}

static int value_equals(const mp_int *a, int64_t expected)
{
    int64_t got;
    if (bounded_get(a, &got) != 0) return 0;
    return got == expected;
}

/* ---------------- in-process engine (child side) ---------------- */

typedef struct {
    int      wfd;             /* pipe for heartbeats/results, -1 to silence */
    const af_options *opt;
} af_engine;

static void send_msg(af_engine *e, const af_msg *m)
{
    if (e->wfd < 0) return;
    const char *p = (const char *)m;
    size_t left = sizeof(*m);
    while (left > 0) {
        ssize_t k = write(e->wfd, p, left);
        if (k > 0) { left -= (size_t)k; p += k; continue; }
        if ((k < 0) && (errno == EINTR)) continue;
        return; /* parent gone: nothing more to report */
    }
}

static void publish_start(af_engine *e, const af_node *n)
{
    af_msg m;
    memset(&m, 0, sizeof(m));
    m.magic = AF_MAGIC;
    m.kind = AF_K_START;
    m.node = n->node;
    m.op = (int32_t)n->op;
    m.alias_mask = n->alias_mask;
    send_msg(e, &m);
}

static void publish_final(af_engine *e, af_status st, uint64_t node, af_opcode op,
                          unsigned role, unsigned alias_mask, int sig_no,
                          uint64_t checked)
{
    af_msg m;
    memset(&m, 0, sizeof(m));
    m.magic = AF_MAGIC;
    m.kind = AF_K_FINAL;
    m.node = node;
    m.op = (int32_t)op;
    m.alias_mask = alias_mask;
    m.status = (int32_t)st;
    m.role = (int32_t)role;
    m.signal_no = (int32_t)sig_no;
    m.checked = checked;
    send_msg(e, &m);
}

/* Core replay.  The trace has already passed model validation, so every
 * reference version is live and every result is in model range. */
static af_status execute(const af_trace *t, af_engine *e, af_result *res)
{
    mp_int slots[AF_SLOTS];
    /* Per node index: slot currently holding its V/Q and R versions. */
    int slot_ver[AF_SLOTS];
    char slot_role[AF_SLOTS];
    size_t i, s;
    af_status status = AF_CLEAN;
    uint64_t fail_node = 0;
    af_opcode fail_op = AF_SET;
    unsigned fail_role = 0, fail_mask = 0;
    int fail_sig = 0;
    uint64_t checked = 0;
    int lib_err = 0;

    for (s = 0; s < AF_SLOTS; ++s) {
        if (mp_init(&slots[s]) != MP_OKAY) {
            while (s > 0) mp_clear(&slots[--s]);
            status = AF_INTERNAL;
            goto out;
        }
        slot_ver[s] = -1;
        slot_role[s] = 0;
    }

    for (i = 0; i < t->count; ++i) {
        const af_node *n = &t->items[i];
        af_op_info info;
        mp_int *out1 = &slots[n->dst1];
        mp_int *out2 = (n->op == AF_DIV) ? &slots[n->dst2] : NULL;

        info.node = n->node;
        info.op = n->op;
        info.alias_mask = n->alias_mask;
        publish_start(e, n);

        if (n->op == AF_SET) {
            mp_set_i64(out1, n->lit);
        } else {
            mp_int *a = &slots[n->slot_a];
            mp_int *b = &slots[n->slot_b];
            mp_err err;
            switch (n->op) {
                case AF_ADD: err = mp_add(a, b, out1); break;
                case AF_SUB: err = mp_sub(a, b, out1); break;
                case AF_MUL: err = mp_mul(a, b, out1); break;
                case AF_DIV: err = mp_div(a, b, out1, out2); break;
                default: err = MP_VAL; break;
            }
            if (err != MP_OKAY) { lib_err = 1; break; }
        }

        /* Test seam: runs only after the genuine library call completed. */
        if (e->opt->after_op != NULL) {
            e->opt->after_op(&info, out1, out2, e->opt->user);
        }

        /* Compare every output of this step, quotient before remainder. */
        if (!value_equals(out1, n->out1)) {
            status = AF_MISMATCH;
            fail_node = n->node;
            fail_op = n->op;
            fail_role = 1;
            fail_mask = n->alias_mask;
            break;
        }
        if ((n->op == AF_DIV) && !value_equals(out2, n->out2)) {
            status = AF_MISMATCH;
            fail_node = n->node;
            fail_op = n->op;
            fail_role = 2;
            fail_mask = n->alias_mask;
            break;
        }
        ++checked;

        /* Commit slot/version bindings (mirrors the reference model). */
        if (n->op == AF_DIV) {
            slot_ver[n->dst1] = (int)i; slot_role[n->dst1] = AF_ROLE_Q;
            slot_ver[n->dst2] = (int)i; slot_role[n->dst2] = AF_ROLE_R;
        } else {
            slot_ver[n->dst1] = (int)i; slot_role[n->dst1] = AF_ROLE_V;
        }
    }

    for (s = 0; s < AF_SLOTS; ++s) mp_clear(&slots[s]);

out:
    if (lib_err) status = AF_INTERNAL;
    res->status = status;
    res->node = fail_node;
    res->op = fail_op;
    res->role = fail_role;
    res->alias_mask = fail_mask;
    res->signal = fail_sig;
    res->checked_nodes = (size_t)checked;
    if (status == AF_CLEAN)
        publish_final(e, AF_CLEAN, 0, AF_SET, 0, 0, 0, checked);
    else if (status == AF_MISMATCH)
        publish_final(e, AF_MISMATCH, fail_node, fail_op, fail_role, fail_mask, 0, checked);
    else
        publish_final(e, AF_INTERNAL, 0, AF_SET, 0, 0, 0, checked);
    return status;
}

/* ---------------- parent-side message reading ---------------- */

/* Block until one full message, EOF, or the per-wait timeout elapses.
 * Returns 0 on a message, 1 on timeout, -1 on EOF/error. */
static int read_msg(int fd, af_msg *m, int wait_ms)
{
    char *p = (char *)m;
    size_t left = sizeof(*m);
    while (left > 0) {
        struct pollfd pfd;
        int pr;
        pfd.fd = fd;
        pfd.events = POLLIN;
        do {
            pr = poll(&pfd, 1, wait_ms > 0 ? wait_ms : 0);
        } while ((pr < 0) && (errno == EINTR));
        if (pr == 0) return 1;
        if (pr < 0) return -1;
        if ((pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) &&
            !(pfd.revents & POLLIN))
            return -1;
        {
            ssize_t k = read(fd, p, left);
            if (k > 0) { left -= (size_t)k; p += k; continue; }
            if (k == 0) return -1;
            if (errno == EINTR) continue;
            return -1;
        }
    }
    return 0;
}

static int remaining_ms(const struct timespec *start, unsigned budget)
{
    struct timespec now;
    long elapsed;
    clock_gettime(CLOCK_MONOTONIC, &now);
    elapsed = (now.tv_sec - start->tv_sec) * 1000L +
              (now.tv_nsec - start->tv_nsec) / 1000000L;
    if (elapsed >= (long)budget) return 0;
    return (int)((long)budget - elapsed);
}

/* ---------------- public entry point ---------------- */

int af_replay(const char *text, size_t len, const af_options *opt, af_result *res)
{
    af_trace t = {0};
    int pipefd[2] = {-1, -1};
    pid_t pid = -1;
    int rc = -1;

    if (res == NULL) return -1;
    result_init(res);
    if ((text == NULL) || (opt == NULL) ||
        (opt->max_nodes == 0) || (opt->max_candidates == 0) ||
        (opt->timeout_ms == 0))
        return -1;

    if (af_parse(text, len, &t) != 0) { res->status = AF_INVALID; return 0; }
    if (af_model_check(&t) != 0) { af_trace_free(&t); res->status = AF_INVALID; return 0; }
    if (t.count > opt->max_nodes) {
        af_trace_free(&t);
        res->status = AF_INTERNAL;
        return -1;
    }

    if (pipe(pipefd) != 0) { af_trace_free(&t); return -1; }

    pid = fork();
    if (pid < 0) goto fail;

    if (pid == 0) {
        af_result child_res;
        af_engine eng;
        /* child: isolated address space and its own pipe endpoint; it never
         * touches the parent's candidate objects. */
        close(pipefd[0]);
        signal(SIGPIPE, SIG_IGN);
        eng.wfd = pipefd[1];
        eng.opt = opt;
        (void)execute(&t, &eng, &child_res);
        close(pipefd[1]);
        _exit(0);
    }

    close(pipefd[1]);
    pipefd[1] = -1;
    {
        struct timespec start;
        af_msg last_start, final_msg, m;
        int have_start = 0, have_final = 0;
        int timed_out = 0;
        int status_loc;

        memset(&last_start, 0, sizeof(last_start));
        memset(&final_msg, 0, sizeof(final_msg));
        clock_gettime(CLOCK_MONOTONIC, &start);

        for (;;) {
            int wait_ms = remaining_ms(&start, opt->timeout_ms);
            int rr = read_msg(pipefd[0], &m, wait_ms <= 0 ? 1 : wait_ms);
            if (rr == 1) {
                if (remaining_ms(&start, opt->timeout_ms) <= 0) { timed_out = 1; break; }
                continue;
            }
            if (rr < 0) break; /* EOF or broken pipe: child exited */
            if (m.magic != AF_MAGIC) continue;
            if (m.kind == AF_K_START) { last_start = m; have_start = 1; }
            else if (m.kind == AF_K_FINAL) { final_msg = m; have_final = 1; }
        }

        if (timed_out) {
            /* Kill, then block until the death is confirmed: no orphans. */
            kill(pid, SIGKILL);
            for (;;) {
                pid_t r2 = waitpid(pid, &status_loc, 0);
                if (r2 == pid) break;
                if ((r2 < 0) && (errno == EINTR)) continue;
                break;
            }
            res->status = AF_TIMEOUT;
            res->role = 0;
            res->signal = 0;
            if (have_start) {
                res->node = last_start.node;
                res->op = (af_opcode)last_start.op;
                res->alias_mask = last_start.alias_mask;
            }
        } else {
            pid_t w;
            for (;;) {
                w = waitpid(pid, &status_loc, 0);
                if (w == pid) break;
                if ((w < 0) && (errno == EINTR)) continue;
                res->status = AF_INTERNAL;
                goto done;
            }
            if (WIFSIGNALED(status_loc)) {
                res->status = AF_SIGNAL;
                res->signal = WTERMSIG(status_loc);
                res->role = 0;
                if (have_start) {
                    res->node = last_start.node;
                    res->op = (af_opcode)last_start.op;
                    res->alias_mask = last_start.alias_mask;
                }
            } else if (have_final && (final_msg.magic == AF_MAGIC)) {
                res->status = (af_status)final_msg.status;
                res->node = final_msg.node;
                res->op = (af_opcode)final_msg.op;
                res->role = (unsigned)final_msg.role;
                res->alias_mask = final_msg.alias_mask;
                res->signal = 0;
                res->checked_nodes = (size_t)final_msg.checked;
            } else {
                /* Exited without a bounded result message. */
                res->status = AF_INTERNAL;
            }
        }
    }
done:
    rc = 0;
fail:
    if (pipefd[0] >= 0) close(pipefd[0]);
    if (pipefd[1] >= 0) close(pipefd[1]);
    af_trace_free(&t);
    return rc;
}

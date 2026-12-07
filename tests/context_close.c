/*
 * tests/context_close.c
 *
 * Task suite for per-context asynchronous lane closing in QuickJS-NG with
 * the qjs:os host path. Registered through task_support/check.h's
 * task_cases[] (the fixed driver in task_support/driver.c supplies main).
 *
 * Four groups:
 *   jobs       - engine job lane attribution and JS_CloseContextJobs API
 *   timers     - qjs:os timers / sleepAsync ownership, close and errors
 *   reentrant  - close from inside a callback, sibling close, tracker cleanup
 *   release    - finalizer identity proof for queue/timer held references
 *
 * Every case creates its own JSRuntime; cases run sequentially in one
 * thread. No main() is defined here.
 */
#include "task_support/check.h"

#include "quickjs.h"
#include "quickjs-libc.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/wait.h>

/* ------------------------------------------------------------------ */
/* small trace / harness helpers                                       */
/* ------------------------------------------------------------------ */

typedef struct {
    const char *label;
    char log[4096];
    int len;
} TLog;

static void tlog_put(TLog *t, const char *s)
{
    int n;
    if (!t || !s)
        return;
    n = (int)strlen(s);
    if (t->len + n + 2 >= (int)sizeof(t->log))
        return; /* keep the trace bounded; the assertions use short marks */
    if (t->len > 0)
        t->log[t->len++] = '|';
    memcpy(t->log + t->len, s, (size_t)n);
    t->len += n;
    t->log[t->len] = '\0';
}

/* JS-facing logger: tlog('mark') appends to the owning context's TLog. */
static JSValue t_c_log(JSContext *ctx, JSValueConst self,
                       int argc, JSValueConst *argv)
{
    TLog *t = (TLog *)JS_GetContextOpaque(ctx);
    const char *s;
    (void)self;
    if (!t)
        return JS_UNDEFINED;
    s = argc > 0 ? JS_ToCString(ctx, argv[0]) : NULL;
    if (s) {
        tlog_put(t, s);
        JS_FreeCString(ctx, s);
    }
    return JS_UNDEFINED;
}

/* Host entry used by the reentrant timer case: close the calling context. */
static JSValue t_c_close_self(JSContext *ctx, JSValueConst self,
                              int argc, JSValueConst *argv)
{
    TLog *t = (TLog *)JS_GetContextOpaque(ctx);
    (void)self; (void)argc; (void)argv;
    tlog_put(t, "host-close");
    js_std_close_context(ctx);
    return JS_UNDEFINED;
}

static JSContext *mk_ctx(JSRuntime *rt, TLog *t)
{
    JSContext *ctx = JS_NewContext(rt);
    if (!ctx)
        return NULL;
    JS_SetContextOpaque(ctx, t);
    if (!js_init_module_os(ctx, "qjs:os")) {
        JS_FreeContext(ctx);
        return NULL;
    }
    JSValue g = JS_GetGlobalObject(ctx);
    if (JS_IsException(g)) {
        JS_FreeContext(ctx);
        return NULL;
    }
    if (JS_SetPropertyStr(ctx, g, "tlog",
                          JS_NewCFunction(ctx, t_c_log, "tlog", 1)) < 0) {
        JS_FreeValue(ctx, g);
        JS_FreeContext(ctx);
        return NULL;
    }
    if (JS_SetPropertyStr(ctx, g, "__closeSelf",
                          JS_NewCFunction(ctx, t_c_close_self, "__closeSelf", 0)) < 0) {
        JS_FreeValue(ctx, g);
        JS_FreeContext(ctx);
        return NULL;
    }
    JS_FreeValue(ctx, g);
    return ctx;
}

static int eval_global(JSContext *ctx, const char *src, const char *file)
{
    JSValue v = JS_Eval(ctx, src, strlen(src), file ? file : "context-close.js",
                        JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(v)) {
        js_std_dump_error(ctx);
        return -1;
    }
    JS_FreeValue(ctx, v);
    return 0;
}

static int eval_module(JSContext *ctx, const char *src, const char *file)
{
    JSValue v = JS_Eval(ctx, src, strlen(src), file ? file : "context-close.mjs",
                        JS_EVAL_TYPE_MODULE);
    if (JS_IsException(v)) {
        js_std_dump_error(ctx);
        return -1;
    }
    JS_FreeValue(ctx, v);
    return 0;
}

/* Evaluate src and require a thrown TypeError; consumes the exception. */
static int expect_typeerror(JSContext *ctx, const char *src)
{
    JSValue v = JS_Eval(ctx, src, strlen(src), "closed-reg.js",
                        JS_EVAL_TYPE_GLOBAL);
    if (!JS_IsException(v)) {
        JS_FreeValue(ctx, v);
        fprintf(stderr, "context_close: expected TypeError for [%s]\n", src);
        return 0;
    }
    JSValue ex = JS_GetException(ctx);
    JSValue name = JS_GetPropertyStr(ctx, ex, "name");
    const char *ns = JS_ToCString(ctx, name);
    int ok = ns != NULL && strcmp(ns, "TypeError") == 0;
    if (!ok)
        fprintf(stderr, "context_close: expected TypeError for [%s], got %s\n",
                src, ns ? ns : "(null)");
    JS_FreeCString(ctx, ns);
    JS_FreeValue(ctx, name);
    JS_FreeValue(ctx, ex);
    return ok;
}

/* Drive the shared queue/timers until js_std_loop_once_ctx reports idle.
   Positive delays are slept (capped at sleep_cap_ms) so real 1..30 ms
   timers fire. Returns the final loop result; 999 means the step cap hit. */
static int pump_until_idle(JSContext *pump, JSContext **err_ctx,
                           int max_steps, int sleep_cap_ms)
{
    int i;
    for (i = 0; i < max_steps; i++) {
        JSContext *ec = NULL;
        int r = js_std_loop_once_ctx(pump, &ec);
        if (err_ctx)
            *err_ctx = ec;
        if (r == -2)
            return -2;
        if (r == -1)
            return -1;
        if (r > 0) {
            int ms = r < sleep_cap_ms ? r : sleep_cap_ms;
            struct timespec ts;
            ts.tv_sec = ms / 1000;
            ts.tv_nsec = (long)(ms % 1000) * 1000000L;
            while (nanosleep(&ts, &ts) && errno == EINTR)
                continue;
        }
    }
    return 999;
}

/* --------------------------------------------------------------- */
/* C job functions                                                  */
/* --------------------------------------------------------------- */

/* Generic marker job: argv[0] is a JS string appended to the context log. */
static JSValue job_mark(JSContext *ctx, int argc, JSValueConst *argv)
{
    TLog *t = (TLog *)JS_GetContextOpaque(ctx);
    const char *s = (argc > 0) ? JS_ToCString(ctx, argv[0]) : NULL;
    if (!s)
        return JS_EXCEPTION;
    tlog_put(t, s);
    JS_FreeCString(ctx, s);
    return JS_UNDEFINED;
}

static int enqueue_mark(JSContext *ctx, const char *mark)
{
    JSValue argv[1];
    int rc;
    argv[0] = JS_NewString(ctx, mark);
    rc = JS_EnqueueJob(ctx, job_mark, 1, argv);
    JS_FreeValue(ctx, argv[0]); /* the queue dups its own reference */
    return rc;
}

/* C job that throws a fresh Error carrying marker in its message and
   stashes the same object on globalThis.__cjobErr for identity checks. */
static JSValue job_throw_marker(JSContext *ctx, int argc, JSValueConst *argv)
{
    const char *marker = (argc > 0) ? JS_ToCString(ctx, argv[0]) : NULL;
    JSValue err, g;
    if (!marker)
        return JS_EXCEPTION;
    err = JS_NewError(ctx);
    JS_SetPropertyStr(ctx, err, "message", JS_NewString(ctx, marker));
    g = JS_GetGlobalObject(ctx);
    JS_SetPropertyStr(ctx, g, "__cjobErr", JS_DupValue(ctx, err));
    JS_FreeValue(ctx, g);
    JS_FreeCString(ctx, marker);
    return JS_Throw(ctx, err); /* transfers err to the runtime exception slot */
}

/* File-global hook for the "close a sibling preview" reentrant job.
   The driver runs cases sequentially on one thread. */
static JSContext *g_sibling_ctx;

static JSValue job_close_sibling(JSContext *ctx, int argc, JSValueConst *argv)
{
    TLog *t = (TLog *)JS_GetContextOpaque(ctx);
    (void)argc; (void)argv;
    tlog_put(t, "A-close-sibling");
    if (g_sibling_ctx)
        js_std_close_context(g_sibling_ctx);
    return JS_UNDEFINED;
}

/* Self-closing job: closes its own lane reentrantly, repeats the close,
   attempts a closed-lane enqueue and the three closed os registrations. */
static JSValue job_close_self(JSContext *ctx, int argc, JSValueConst *argv)
{
    TLog *t = (TLog *)JS_GetContextOpaque(ctx);
    JSValue late;
    int rc, t1, t2, t3;
    (void)argc; (void)argv;

    tlog_put(t, "A-close-job");
    js_std_close_context(ctx); /* first, reentrant */
    js_std_close_context(ctx); /* idempotent repeat */

    late = JS_NewString(ctx, "A-LATE-JOB");
    rc = JS_EnqueueJob(ctx, job_mark, 1, &late);
    JS_FreeValue(ctx, late);
    if (rc != 0) {
        tlog_put(t, "A-ENQ-BAD");
        return JS_ThrowTypeError(ctx, "closed JS_EnqueueJob must return 0");
    }

    t1 = expect_typeerror(ctx, "globalThis.os.setTimeout(function(){}, 1)");
    t2 = expect_typeerror(ctx, "globalThis.os.setInterval(function(){}, 1)");
    t3 = expect_typeerror(ctx, "globalThis.os.sleepAsync(1)");
    tlog_put(t, (t1 && t2 && t3) ? "A-REG-BLOCKED" : "A-REG-BAD");
    return JS_UNDEFINED;
}

/* --------------------------------------------------------------- */
/* log assertion helpers                                            */
/* --------------------------------------------------------------- */

static int log_contains(const char *log, const char *mark)
{
    return strstr(log ? log : "", mark) != NULL;
}

/* Return the index (offset) of mark in log, or -1. */
static long log_index(const char *log, const char *mark)
{
    const char *p = strstr(log ? log : "", mark);
    return p ? (long)(p - log) : -1;
}

/* Marks must all appear, strictly in the given order. */
static int log_order_ok(const char *log, const char *const *marks, int n)
{
    long pos = -1;
    int i;
    for (i = 0; i < n; i++) {
        long off = log_index(log, marks[i]);
        if (off < 0) {
            fprintf(stderr, "context_close: missing mark '%s' in trace [%s]\n",
                    marks[i], log ? log : "");
            return 0;
        }
        if (off <= pos) {
            fprintf(stderr, "context_close: order violation '%s' at %ld after %ld in [%s]\n",
                    marks[i], off, pos, log ? log : "");
            return 0;
        }
        pos = off;
    }
    return 1;
}

static int log_count(const char *log, const char *mark)
{
    int count = 0;
    const char *p = log ? log : "";
    size_t mlen = strlen(mark);
    while ((p = strstr(p, mark)) != NULL) {
        count++;
        p += mlen;
    }
    return count;
}

/* ------------------------------------------------------------------ */
/* GROUP jobs                                                          */
/* ------------------------------------------------------------------ */

/* Two previews with interleaved C jobs; A is closed before its first
   callback starts. Only B's FIFO sequence may run. */
static int case_jobs_interleave_close_before(void)
{
    JSRuntime *rt = JS_NewRuntime();
    TLog la = { .label = "A" }, lb = { .label = "B" };
    JSContext *a, *b, *ec = NULL;
    int r;

    TASK_CHECK(rt != NULL);
    js_std_init_handlers(rt);
    a = mk_ctx(rt, &la);
    b = mk_ctx(rt, &lb);
    TASK_CHECK(a && b);

    TASK_CHECK(enqueue_mark(a, "A1") == 0);
    TASK_CHECK(enqueue_mark(b, "B1") == 0);
    TASK_CHECK(enqueue_mark(a, "A2") == 0);
    TASK_CHECK(enqueue_mark(b, "B2") == 0);
    TASK_CHECK(enqueue_mark(a, "A3") == 0);
    TASK_CHECK(enqueue_mark(b, "B3") == 0);

    /* The global queue head is A's first job and reports A as owner. */
    TASK_CHECK(JS_GetPendingJobContext(rt) == a);

    /* Close A before pumping anything: its whole lane is discarded. */
    js_std_close_context(a);
    TASK_CHECK(JS_IsContextJobsClosed(a));
    TASK_CHECK(!JS_IsContextJobsClosed(b));
    TASK_CHECK(JS_GetPendingJobContext(rt) == b);

    r = pump_until_idle(b, &ec, 200, 10);
    TASK_CHECK(r == -1);
    TASK_CHECK(ec == NULL);

    TASK_CHECK(strcmp(la.log, "") == 0);
    TASK_CHECK(strcmp(lb.log, "B1|B2|B3") == 0);
    TASK_CHECK(!JS_IsJobPending(rt));

    js_std_free_handlers(rt);
    JS_FreeContext(a);
    JS_FreeContext(b);
    JS_RunGC(rt);
    JS_FreeRuntime(rt);
    return 0;
}

/* Engine-only lane API: query starts false, close drains only this
   context's entries, post-close enqueue is a 0-returning no-op that does
   not consume the borrowed value, and sibling/eval/runtime keep working. */
static int case_jobs_engine_lane_api(void)
{
    JSRuntime *rt = JS_NewRuntime();
    TLog ta = { .label = "A" }, tb = { .label = "B" };
    JSContext *a, *b, *ec = NULL;
    JSValue borrowed, eval_ret;
    const char *s;
    int32_t iv = 0;
    int r;

    TASK_CHECK(rt != NULL);
    js_std_init_handlers(rt);
    a = mk_ctx(rt, &ta);
    b = mk_ctx(rt, &tb);
    TASK_CHECK(a && b);

    TASK_CHECK(!JS_IsContextJobsClosed(a));

    borrowed = JS_NewString(a, "borrowed-value");
    TASK_CHECK(JS_EnqueueJob(a, job_mark, 1, &borrowed) == 0);

    JS_CloseContextJobs(a);
    TASK_CHECK(JS_IsContextJobsClosed(a));
    JS_CloseContextJobs(a); /* idempotent */
    TASK_CHECK(JS_IsContextJobsClosed(a));

    /* Closed-lane enqueue succeeds as no-op ... */
    TASK_CHECK(JS_EnqueueJob(a, job_mark, 1, &borrowed) == 0);
    /* ... and the caller's borrowed value is untouched and still owned. */
    s = JS_ToCString(a, borrowed);
    TASK_CHECK(s != NULL && strcmp(s, "borrowed-value") == 0);
    JS_FreeCString(a, s);
    JS_FreeValue(a, borrowed);

    /* The closed context itself and the runtime remain usable. */
    eval_ret = JS_Eval(a, "1 + 41", 6, "lane.js", JS_EVAL_TYPE_GLOBAL);
    TASK_CHECK(!JS_IsException(eval_ret));
    TASK_CHECK(JS_ToInt32(a, &iv, eval_ret) == 0 && iv == 42);
    JS_FreeValue(a, eval_ret);

    /* Sibling lane still drains in order. */
    TASK_CHECK(enqueue_mark(b, "B-live") == 0);
    r = pump_until_idle(b, &ec, 50, 10);
    TASK_CHECK(r == -1 && ec == NULL);
    TASK_CHECK(strcmp(tb.log, "B-live") == 0);
    /* The pre-close A job was discarded, not executed. */
    TASK_CHECK(strcmp(ta.log, "") == 0);
    TASK_CHECK(!JS_IsJobPending(rt));

    js_std_free_handlers(rt);
    JS_FreeContext(a);
    JS_FreeContext(b);
    JS_RunGC(rt);
    JS_FreeRuntime(rt);
    return 0;
}

/* A custom C job owned by A throws while B drives the loop: the -2 error
   context must be A and JS_GetException(A) returns the exact Error object
   the C job created (also stashed as globalThis.__cjobErr). */
static int case_jobs_cjob_error_attribution(void)
{
    JSRuntime *rt = JS_NewRuntime();
    TLog la = { .label = "A" }, lb = { .label = "B" };
    JSContext *a, *b, *ec = NULL;
    JSValue mark_arg, ex, stored, g, msg;
    const char *ms;
    int r;

    TASK_CHECK(rt != NULL);
    js_std_init_handlers(rt);
    a = mk_ctx(rt, &la);
    b = mk_ctx(rt, &lb);
    TASK_CHECK(a && b);

    mark_arg = JS_NewString(a, "A-CJOB-BOOM-MARKER-9090");
    TASK_CHECK(JS_EnqueueJob(a, job_throw_marker, 1, &mark_arg) == 0);
    JS_FreeValue(a, mark_arg); /* queue dupped it */

    /* A normal B job behind the failing A job must not be reached in the
       same pump call: loop_once stops at the first error. It is enqueued
       after the thrower to prove attribution, not execution order here. */
    TASK_CHECK(enqueue_mark(b, "B-AFTER-CJOB-ERR") == 0);

    r = pump_until_idle(b, &ec, 50, 10);
    TASK_CHECK(r == -2);
    TASK_CHECK(ec == a); /* not the pump context b */

    ex = JS_GetException(a);
    TASK_CHECK(!JS_IsUndefined(ex) && !JS_IsNull(ex));
    TASK_CHECK(JS_IsError(ex));
    msg = JS_GetPropertyStr(a, ex, "message");
    ms = JS_ToCString(a, msg);
    TASK_CHECK(ms != NULL && strstr(ms, "A-CJOB-BOOM-MARKER-9090") != NULL);
    JS_FreeCString(a, ms);
    JS_FreeValue(a, msg);

    g = JS_GetGlobalObject(a);
    stored = JS_GetPropertyStr(a, g, "__cjobErr");
    TASK_CHECK(JS_IsSameValue(a, ex, stored));
    JS_FreeValue(a, stored);
    JS_FreeValue(a, g);
    JS_FreeValue(a, ex);

    TASK_CHECK(!JS_HasException(b));

    /* Clear the runtime exception and pump again: B's queued mark runs. */
    ec = NULL;
    r = pump_until_idle(b, &ec, 50, 10);
    TASK_CHECK(r == -1 && ec == NULL);
    TASK_CHECK(strcmp(lb.log, "B-AFTER-CJOB-ERR") == 0);

    js_std_free_handlers(rt);
    JS_FreeContext(a);
    JS_FreeContext(b);
    JS_RunGC(rt);
    JS_FreeRuntime(rt);
    return 0;
}

/* ------------------------------------------------------------------ */
/* GROUP timers                                                        */
/* ------------------------------------------------------------------ */

static const char *timer_close_a_src =
    "import * as os from 'qjs:os';\n"
    "globalThis.os = os;\n"
    "os.setTimeout(() => tlog('A-TIMEOUT'), 1);\n"
    "os.setInterval(() => tlog('A-INTERVAL'), 1);\n"
    "os.sleepAsync(1).then(() => tlog('A-SLEEP'), () => tlog('A-SLEEP-REJ'));\n";

static const char *timer_close_b_src =
    "import * as os from 'qjs:os';\n"
    "globalThis.os = os;\n"
    "os.setTimeout(() => tlog('B1'), 5);\n"
    "os.setTimeout(() => tlog('B2'), 12);\n"
    "os.setTimeout(() => tlog('B3'), 20);\n"
    "let n = 0;\n"
    "const iv = os.setInterval(() => { tlog('B-IV' + (++n)); if (n === 2) os.clearInterval(iv); }, 1);\n"
    "globalThis.__clearId = os.setTimeout(() => tlog('B-CLEARED'), 100000);\n"
    "os.clearTimeout(globalThis.__clearId);\n";

/* Close A before its timers fire: every A timer/sleep wait is retired and
   the closed context rejects new registrations with TypeError, while B's
   deadline-ordered timers and interval sequence complete. */
static int case_timers_close_removes_lane(void)
{
    JSRuntime *rt = JS_NewRuntime();
    TLog la = { .label = "A" }, lb = { .label = "B" };
    JSContext *a, *b, *ec = NULL;
    static const char *order[] = { "B1", "B2", "B3" };
    int r;

    TASK_CHECK(rt != NULL);
    js_std_init_handlers(rt);
    a = mk_ctx(rt, &la);
    b = mk_ctx(rt, &lb);
    TASK_CHECK(a && b);

    TASK_CHECK(eval_module(a, timer_close_a_src, "timer-a.mjs") == 0);
    TASK_CHECK(eval_module(b, timer_close_b_src, "timer-b.mjs") == 0);

    js_std_close_context(a);
    TASK_CHECK(JS_IsContextJobsClosed(a));

    /* clearTimeout/clearInterval stay callable on a closed context and
       the three registration entries now throw TypeError without alloc. */
    TASK_CHECK(eval_global(a, "os.clearTimeout(1); os.clearInterval(2);", "clear-closed.js") == 0);
    TASK_CHECK(expect_typeerror(a, "os.setTimeout(function(){}, 1)"));
    TASK_CHECK(expect_typeerror(a, "os.setInterval(function(){}, 1)"));
    TASK_CHECK(expect_typeerror(a, "os.sleepAsync(1)"));

    r = pump_until_idle(b, &ec, 500, 10);
    TASK_CHECK(r == -1);
    TASK_CHECK(ec == NULL);

    /* Closed side produced nothing, including no late callbacks. */
    TASK_CHECK(strcmp(la.log, "") == 0);

    /* Live side: deadline order preserved and interval ticks in order. */
    TASK_CHECK(log_order_ok(lb.log, order, 3));
    TASK_CHECK(log_index(lb.log, "B-IV1") >= 0);
    TASK_CHECK(log_order_ok(lb.log, (const char *[]){ "B-IV1", "B-IV2" }, 2));
    TASK_CHECK(log_count(lb.log, "B-IV1") == 1);
    TASK_CHECK(log_count(lb.log, "B-IV2") == 1);
    TASK_CHECK(!log_contains(lb.log, "B-CLEARED"));

    js_std_free_handlers(rt);
    JS_FreeContext(a);
    JS_FreeContext(b);
    JS_RunGC(rt);
    JS_FreeRuntime(rt);
    return 0;
}

/* B drives the loop but A's timer throws: error_ctx must be A and the
   original Error object must be retrievable from A. After clearing the
   exception the sibling B timer still runs. */
static int case_timers_error_attribution(void)
{
    JSRuntime *rt = JS_NewRuntime();
    TLog la = { .label = "A" }, lb = { .label = "B" };
    JSContext *a, *b, *ec = NULL;
    JSValue ex, stored, g, msg;
    const char *ms;
    int r;

    static const char *src_a =
        "import * as os from 'qjs:os';\n"
        "globalThis.os = os;\n"
        "globalThis.__timerErr = new Error('A-TIMER-BOOM-MARKER-4242');\n"
        "os.setTimeout(() => { throw globalThis.__timerErr; }, 1);\n";
    static const char *src_b =
        "import * as os from 'qjs:os';\n"
        "globalThis.os = os;\n"
        "os.setTimeout(() => tlog('B-AFTER-A-ERROR'), 30);\n";

    TASK_CHECK(rt != NULL);
    js_std_init_handlers(rt);
    a = mk_ctx(rt, &la);
    b = mk_ctx(rt, &lb);
    TASK_CHECK(a && b);
    TASK_CHECK(eval_module(a, src_a, "timer-err-a.mjs") == 0);
    TASK_CHECK(eval_module(b, src_b, "timer-err-b.mjs") == 0);

    r = pump_until_idle(b, &ec, 200, 10);
    TASK_CHECK(r == -2);
    TASK_CHECK(ec == a); /* not the pump context b */

    /* Retrieve the original exception object from the owning context. */
    ex = JS_GetException(a);
    TASK_CHECK(!JS_IsUndefined(ex) && !JS_IsNull(ex));
    TASK_CHECK(JS_IsError(ex));
    msg = JS_GetPropertyStr(a, ex, "message");
    ms = JS_ToCString(a, msg);
    TASK_CHECK(ms != NULL && strstr(ms, "A-TIMER-BOOM-MARKER-4242") != NULL);
    JS_FreeCString(a, ms);
    JS_FreeValue(a, msg);

    /* It is the exact object the timer callback threw (stashed globally). */
    g = JS_GetGlobalObject(a);
    stored = JS_GetPropertyStr(a, g, "__timerErr");
    TASK_CHECK(JS_IsSameValue(a, ex, stored));
    JS_FreeValue(a, stored);
    JS_FreeValue(a, g);
    JS_FreeValue(a, ex);

    /* The pump context carries no separate pending exception. */
    TASK_CHECK(!JS_HasException(b));

    /* Host handled the error: keep pumping B; its timer still completes. */
    ec = NULL;
    r = pump_until_idle(b, &ec, 200, 10);
    TASK_CHECK(r == -1 && ec == NULL);
    TASK_CHECK(log_contains(lb.log, "B-AFTER-A-ERROR"));
    TASK_CHECK(strcmp(la.log, "") == 0); /* A's throwing callback logs nothing */

    js_std_free_handlers(rt);
    JS_FreeContext(a);
    JS_FreeContext(b);
    JS_RunGC(rt);
    JS_FreeRuntime(rt);
    return 0;
}

/* Closing a context cancels the sleepAsync completion action but the
   host-held Promise stays pending; neither fulfill nor reject runs. */
static int case_timers_sleep_promise_pending(void)
{
    JSRuntime *rt = JS_NewRuntime();
    TLog la = { .label = "A" }, lb = { .label = "B" };
    JSContext *a, *b, *ec = NULL;
    JSValue g, p;
    int r;

    static const char *src_a =
        "import * as os from 'qjs:os';\n"
        "globalThis.os = os;\n"
        "globalThis.__sleepP = os.sleepAsync(60000);\n"
        "__sleepP.then(() => tlog('A-SLEEP-FULFILLED'),\n"
        "              (e) => tlog('A-SLEEP-REJECTED'));\n";
    static const char *src_b =
        "import * as os from 'qjs:os';\n"
        "globalThis.os = os;\n"
        "os.setTimeout(() => tlog('B-SLEEP-PEER-OK'), 1);\n";

    TASK_CHECK(rt != NULL);
    js_std_init_handlers(rt);
    a = mk_ctx(rt, &la);
    b = mk_ctx(rt, &lb);
    TASK_CHECK(a && b);
    TASK_CHECK(eval_module(a, src_a, "sleep-a.mjs") == 0);
    TASK_CHECK(eval_module(b, src_b, "sleep-b.mjs") == 0);

    js_std_close_context(a); /* retires the 60s sleep waiter */
    TASK_CHECK(JS_IsContextJobsClosed(a));

    r = pump_until_idle(b, &ec, 200, 10);
    TASK_CHECK(r == -1 && ec == NULL);
    TASK_CHECK(log_contains(lb.log, "B-SLEEP-PEER-OK"));

    /* The A promise is still pending in the still-alive A context. */
    g = JS_GetGlobalObject(a);
    p = JS_GetPropertyStr(a, g, "__sleepP");
    TASK_CHECK(JS_PromiseState(a, p) == JS_PROMISE_PENDING);
    JS_FreeValue(a, p);
    JS_FreeValue(a, g);

    /* No completion callback of either kind ran for A's sleep promise. */
    TASK_CHECK(!log_contains(la.log, "A-SLEEP-FULFILLED"));
    TASK_CHECK(!log_contains(la.log, "A-SLEEP-REJECTED"));
    TASK_CHECK(strcmp(la.log, "") == 0);

    js_std_free_handlers(rt);
    JS_FreeContext(a);
    JS_FreeContext(b);
    JS_RunGC(rt);
    JS_FreeRuntime(rt);
    return 0;
}

/* ------------------------------------------------------------------ */
/* GROUP reentrant                                                     */
/* ------------------------------------------------------------------ */

/* A's own queued job closes A while it is running, repeats the close,
   attempts reentrant enqueue/registration; A's later queued job vanishes
   and B's interleaved jobs finish in order. */
static int case_reentrant_close_self_in_job(void)
{
    JSRuntime *rt = JS_NewRuntime();
    TLog la = { .label = "A" }, lb = { .label = "B" };
    JSContext *a, *b, *ec = NULL;
    int r;

    TASK_CHECK(rt != NULL);
    js_std_init_handlers(rt);
    a = mk_ctx(rt, &la);
    b = mk_ctx(rt, &lb);
    TASK_CHECK(a && b);
    TASK_CHECK(eval_module(a,
        "import * as os from 'qjs:os'; globalThis.os = os;\n",
        "os-setup.mjs") == 0);

    /* Queue order: A-close-self, B1, A-after, B2. */
    {
        JSValue argv[1] = { JS_UNDEFINED };
        TASK_CHECK(JS_EnqueueJob(a, job_close_self, 0, argv) == 0);
    }
    TASK_CHECK(enqueue_mark(b, "B1") == 0);
    TASK_CHECK(enqueue_mark(a, "A-AFTER-CLOSE") == 0);
    TASK_CHECK(enqueue_mark(b, "B2") == 0);

    r = pump_until_idle(b, &ec, 200, 10);
    TASK_CHECK(r == -1 && ec == NULL);

    TASK_CHECK(JS_IsContextJobsClosed(a));
    TASK_CHECK(!JS_IsContextJobsClosed(b));
    TASK_CHECK(strcmp(la.log, "A-close-job|A-REG-BLOCKED") == 0);
    TASK_CHECK(strcmp(lb.log, "B1|B2") == 0);
    TASK_CHECK(!log_contains(la.log, "A-AFTER-CLOSE"));
    TASK_CHECK(!log_contains(la.log, "A-LATE-JOB"));
    TASK_CHECK(!JS_IsJobPending(rt));

    js_std_free_handlers(rt);
    JS_FreeContext(a);
    JS_FreeContext(b);
    JS_RunGC(rt);
    JS_FreeRuntime(rt);
    return 0;
}

/* A's running callback closes the sibling preview B which still has queued
   jobs and a pending timer; A's own follow-up job and timer survive. */
static int case_reentrant_close_sibling(void)
{
    JSRuntime *rt = JS_NewRuntime();
    TLog la = { .label = "A" }, lb = { .label = "B" };
    JSContext *a, *b, *ec = NULL;
    int r;

    static const char *src_b_timer =
        "import * as os from 'qjs:os';\n"
        "globalThis.os = os;\n"
        "os.setTimeout(() => tlog('B-TIMER-VANISH'), 1);\n";
    static const char *src_a_timer =
        "import * as os from 'qjs:os';\n"
        "globalThis.os = os;\n"
        "os.setTimeout(() => tlog('A-TIMER-LIVE'), 5);\n";

    TASK_CHECK(rt != NULL);
    js_std_init_handlers(rt);
    a = mk_ctx(rt, &la);
    b = mk_ctx(rt, &lb);
    TASK_CHECK(a && b);
    TASK_CHECK(eval_module(b, src_b_timer, "sib-b.mjs") == 0);
    TASK_CHECK(eval_module(a, src_a_timer, "sib-a.mjs") == 0);

    g_sibling_ctx = b;
    {
        JSValue argv[1] = { JS_UNDEFINED };
        TASK_CHECK(JS_EnqueueJob(a, job_close_sibling, 0, argv) == 0);
    }
    TASK_CHECK(enqueue_mark(b, "B-JOB-VANISH-1") == 0);
    TASK_CHECK(enqueue_mark(a, "A-JOB-LIVE") == 0);
    TASK_CHECK(enqueue_mark(b, "B-JOB-VANISH-2") == 0);

    /* Pump driven by A (the closer's context), not by B. */
    r = pump_until_idle(a, &ec, 300, 10);
    g_sibling_ctx = NULL;
    TASK_CHECK(r == -1 && ec == NULL);

    TASK_CHECK(JS_IsContextJobsClosed(b));
    TASK_CHECK(!JS_IsContextJobsClosed(a));
    TASK_CHECK(log_order_ok(la.log,
        (const char *[]){ "A-close-sibling", "A-JOB-LIVE", "A-TIMER-LIVE" }, 3));
    TASK_CHECK(strcmp(lb.log, "") == 0);
    TASK_CHECK(!JS_IsJobPending(rt));

    js_std_free_handlers(rt);
    JS_FreeContext(a);
    JS_FreeContext(b);
    JS_RunGC(rt);
    JS_FreeRuntime(rt);
    return 0;
}

/* Close the running context from inside its own repeating interval
   callback (the entry is still linked when close retires timers). The
   in-flight tick finishes and the reentrant registration is blocked; the
   interval's later ticks never run; the sibling interval completes. */
static int case_reentrant_close_self_in_timer(void)
{
    JSRuntime *rt = JS_NewRuntime();
    TLog la = { .label = "A" }, lb = { .label = "B" };
    JSContext *a, *b, *ec = NULL;
    int r;

    static const char *src_a =
        "import * as os from 'qjs:os';\n"
        "globalThis.os = os;\n"
        "let n = 0;\n"
        "os.setInterval(() => {\n"
        "  n++;\n"
        "  tlog('A-TICK-' + n);\n"
        "  if (n === 1) {\n"
        "    __closeSelf();\n"
        "    try { os.setTimeout(() => tlog('A-LATE-TIMER'), 1); }\n"
        "    catch (e) { tlog('A-REG-' + e.name); }\n"
        "  }\n"
        "}, 1);\n";
    static const char *src_b =
        "import * as os from 'qjs:os';\n"
        "globalThis.os = os;\n"
        "let m = 0;\n"
        "const iv = os.setInterval(() => {\n"
        "  m++;\n"
        "  tlog('B-TICK-' + m);\n"
        "  if (m === 2) os.clearInterval(iv);\n"
        "}, 1);\n"
        "os.setTimeout(() => tlog('B-TIMER-DONE'), 6);\n";

    TASK_CHECK(rt != NULL);
    js_std_init_handlers(rt);
    a = mk_ctx(rt, &la);
    b = mk_ctx(rt, &lb);
    TASK_CHECK(a && b);
    TASK_CHECK(eval_module(a, src_a, "reent-timer-a.mjs") == 0);
    TASK_CHECK(eval_module(b, src_b, "reent-timer-b.mjs") == 0);

    /* B drives the loop while A's interval closes A from within. */
    r = pump_until_idle(b, &ec, 400, 10);
    TASK_CHECK(r == -1 && ec == NULL);

    TASK_CHECK(JS_IsContextJobsClosed(a));
    TASK_CHECK(strcmp(la.log, "A-TICK-1|host-close|A-REG-TypeError") == 0);
    TASK_CHECK(!log_contains(la.log, "A-TICK-2"));
    TASK_CHECK(!log_contains(la.log, "A-LATE-TIMER"));
    TASK_CHECK(log_order_ok(lb.log,
        (const char *[]){ "B-TICK-1", "B-TICK-2", "B-TIMER-DONE" }, 3));

    js_std_free_handlers(rt);
    JS_FreeContext(a);
    JS_FreeContext(b);
    JS_RunGC(rt);
    JS_FreeRuntime(rt);
    return 0;
}

/* Forked child: exercises the real promise-rejection tracker and the
   js_std_loop() report path. In unhandled mode the child must die with
   status 1 after reporting only B's rejection (A's record was removed by
   close); in handled mode the child exits 0 with no report. */
static int rejection_child_main(int handled, int err_fd)
{
    int devnull = open("/dev/null", O_WRONLY);
    if (devnull >= 0) {
        dup2(devnull, STDOUT_FILENO);
        if (devnull != STDOUT_FILENO)
            close(devnull);
    }
    dup2(err_fd, STDERR_FILENO);
    if (err_fd != STDERR_FILENO)
        close(err_fd);

    JSRuntime *rt = JS_NewRuntime();
    TLog la = { .label = "A" }, lb = { .label = "B" };
    JSContext *a, *b, *ec = NULL;
    int r;

    if (!rt)
        _exit(90);
    js_std_init_handlers(rt);
    JS_SetHostPromiseRejectionTracker(rt, js_std_promise_rejection_tracker, NULL);
    a = mk_ctx(rt, &la);
    b = mk_ctx(rt, &lb);
    if (!a || !b)
        _exit(91);

    if (eval_global(a,
        "globalThis.__ra = Promise.reject(new Error('A-CLOSED-REJ-MARKER-7Q'));",
        "rej-a.js") != 0)
        _exit(92);
    if (eval_global(b,
        "globalThis.__rb = Promise.reject(new Error('B-LIVE-REJ-MARKER-7Q'));",
        "rej-b.js") != 0)
        _exit(93);

    if (handled) {
        if (eval_global(b, "__rb.catch(function () { globalThis.__handled = 1; });",
                        "rej-catch.js") != 0)
            _exit(94);
        r = pump_until_idle(b, &ec, 100, 5);
        if (r != -1 || ec != NULL) {
            fprintf(stderr, "handled rejection pump returned %d ec=%p\n",
                    r, (void *)ec);
            _exit(95);
        }
    }

    js_std_close_context(a);

    /* Existing loop performs js_std_promise_rejection_check(): it calls
       exit(1) when unhandled records remain. */
    (void)js_std_loop(b);

    fprintf(stderr, "rejection child loop returned normally handled=%d\n", handled);
    js_std_free_handlers(rt);
    JS_FreeContext(a);
    JS_FreeContext(b);
    JS_RunGC(rt);
    JS_FreeRuntime(rt);
    _exit(0);
}

static int run_rejection_fork(int handled, char *out, size_t outsz, int *wait_status)
{
    int pf[2];
    pid_t pid;
    if (pipe(pf) != 0)
        return -1;
    pid = fork();
    if (pid < 0) {
        close(pf[0]);
        close(pf[1]);
        return -1;
    }
    if (pid == 0) {
        close(pf[0]);
        rejection_child_main(handled, pf[1]);
        _exit(127); /* should be unreachable */
    }
    close(pf[1]);
    {
        size_t total = 0;
        ssize_t n;
        while (total + 1 < outsz &&
               (n = read(pf[0], out + total, outsz - 1 - total)) > 0)
            total += (size_t)n;
        out[total] = '\0';
    }
    close(pf[0]);
    waitpid(pid, wait_status, 0);
    return 0;
}

static int case_reentrant_rejection_tracker_cleanup(void)
{
    char out[8192];
    int status = 0;

    /* Unhandled B survives A's close: the tracker report fires for B only. */
    TASK_CHECK(run_rejection_fork(0, out, sizeof(out), &status) == 0);
    TASK_CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 1);
    TASK_CHECK(log_contains(out, "B-LIVE-REJ-MARKER-7Q"));
    TASK_CHECK(!log_contains(out, "A-CLOSED-REJ-MARKER-7Q"));
    TASK_CHECK(log_contains(out, "Possibly unhandled promise rejection"));

    /* When B's rejection is handled, no report is pending after A closes:
       the child's js_std_loop() returns and the child exits 0 quietly. */
    memset(out, 0, sizeof(out));
    TASK_CHECK(run_rejection_fork(1, out, sizeof(out), &status) == 0);
    TASK_CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    TASK_CHECK(!log_contains(out, "Possibly unhandled promise rejection"));

    return 0;
}

/* ------------------------------------------------------------------ */
/* GROUP release: finalizer identity proof                             */
/* ------------------------------------------------------------------ */

#define REL_N 8

enum rel_stage {
    ST_SETUP = 0,
    ST_CLOSE = 1,
    ST_GC1 = 2,
    ST_HOSTFREE = 3,
    ST_PUMPB = 4,
    ST_FREEA = 5,
    ST_FREEB = 6,
    ST_GC2 = 7,
    ST_FREERT = 8
};

typedef struct {
    int id;
    int times;    /* number of finalizer calls for this exact object */
    int nev;      /* number of recorded stage events */
    int stages[4];
    int calls;    /* how often the callable object was invoked */
} RelSlot;

static RelSlot rel_slots[REL_N];
static int rel_stage;
static JSClassID rel_class_id;
static int rel_job_runs;

static void rel_finalizer(JSRuntime *rt, JSValueConst val)
{
    RelSlot *s;
    (void)rt;
    s = (RelSlot *)JS_GetOpaque(val, rel_class_id);
    if (!s)
        return;
    s->times++;
    if (s->nev < 4)
        s->stages[s->nev++] = rel_stage;
}

static JSValue rel_call(JSContext *ctx, JSValueConst func_obj,
                       JSValueConst this_val, int argc, JSValueConst *argv,
                       int flags)
{
    RelSlot *s = (RelSlot *)JS_GetOpaque2(ctx, this_val, rel_class_id);
    (void)func_obj; (void)argc; (void)argv; (void)flags;
    if (s)
        s->calls++;
    return JS_UNDEFINED;
}

static const JSClassDef rel_class_def = {
    .class_name = "context_close_tracked_object",
    .finalizer = rel_finalizer,
    .gc_mark = NULL,
    .call = rel_call,
    .exotic = NULL
};

static JSValue rel_noop_job(JSContext *ctx, int argc, JSValueConst *argv)
{
    (void)ctx; (void)argc; (void)argv;
    rel_job_runs++;
    return JS_UNDEFINED;
}

static JSValue rel_make(JSContext *ctx, int id)
{
    JSValue v = JS_NewObjectClass(ctx, rel_class_id);
    if (!JS_IsException(v))
        JS_SetOpaque(v, &rel_slots[id]);
    return v;
}

/* Queue-held argument/function references and a far-future timer function
   reference must be released by js_std_close_context(); objects rooted by
   the host or by sibling globals survive until their own release stage.
   Every tracked object is identified by its slot and must finalize exactly
   once across explicit GC / JS_FreeContext / JS_FreeRuntime. */
static int case_release_queue_and_timer_refs(void)
{
    JSRuntime *rt;
    JSContext *a, *b, *ec = NULL;
    TLog la = { .label = "A" }, lb = { .label = "B" };
    JSValue v0, v1, v2, v3, v4, v5, v6, v7;
    JSValue os_ns, set_to, call_args[2], ret, g;
    static const int expected_stage[REL_N] = {
        ST_CLOSE,     /* 0: queue arg in job J1 */
        ST_CLOSE,     /* 1: queue arg in job J2 */
        ST_CLOSE,     /* 2: callable "function reference" in J1 argv */
        ST_CLOSE,     /* 3: far-future timer callback reference */
        ST_HOSTFREE,  /* 4: host keeps its own JSValue until later */
        ST_FREEA,     /* 5: rooted by A global */
        ST_FREEB,     /* 6: rooted by B global */
        ST_PUMPB      /* 7: B queued job argument, released when job runs */
    };
    int i, r;

    memset(rel_slots, 0, sizeof(rel_slots));
    rel_stage = ST_SETUP;
    rel_job_runs = 0;

    rt = JS_NewRuntime();
    TASK_CHECK(rt != NULL);
    js_std_init_handlers(rt);
    TASK_CHECK(JS_NewClassID(rt, &rel_class_id) != 0);
    TASK_CHECK(JS_NewClass(rt, rel_class_id, &rel_class_def) == 0);

    a = mk_ctx(rt, &la);
    b = mk_ctx(rt, &lb);
    TASK_CHECK(a && b);

    /* os global in A so we can invoke the real qjs:os setTimeout from C. */
    TASK_CHECK(eval_module(a,
        "import * as os from 'qjs:os'; globalThis.os = os;\n",
        "rel-os.mjs") == 0);

    for (i = 0; i < REL_N; i++)
        rel_slots[i].id = i;

    v0 = rel_make(a, 0);
    v1 = rel_make(a, 1);
    v2 = rel_make(a, 2); /* callable: class has a call handler */
    v3 = rel_make(a, 3); /* callable: used as timer callback */
    v4 = rel_make(a, 4); /* host-retained */
    v5 = rel_make(a, 5); /* A-global-rooted */
    v6 = rel_make(b, 6); /* B-global-rooted */
    v7 = rel_make(b, 7); /* B queue arg */
    TASK_CHECK(!JS_IsException(v0) && !JS_IsException(v1) &&
               !JS_IsException(v2) && !JS_IsException(v3) &&
               !JS_IsException(v4) && !JS_IsException(v5) &&
               !JS_IsException(v6) && !JS_IsException(v7));
    TASK_CHECK(JS_IsFunction(a, v2) && JS_IsFunction(a, v3));

    /* A queue: J1 holds data arg v0 and callable function ref v2;
       J2 holds data arg v1. Enqueue dups; then drop host refs for 0..3. */
    {
        JSValue argv_j1[2] = { v0, v2 };
        JSValue argv_j2[1] = { v1 };
        TASK_CHECK(JS_EnqueueJob(a, rel_noop_job, 2, argv_j1) == 0);
        TASK_CHECK(JS_EnqueueJob(a, rel_noop_job, 1, argv_j2) == 0);
    }
    JS_FreeValue(a, v0);
    JS_FreeValue(a, v1);
    JS_FreeValue(a, v2);

    /* A timer holding v3 as its callback, scheduled far enough out that
       it can never fire during the test. Invoke the real os.setTimeout. */
    g = JS_GetGlobalObject(a);
    os_ns = JS_GetPropertyStr(a, g, "os");
    JS_FreeValue(a, g);
    TASK_CHECK(!JS_IsException(os_ns));
    set_to = JS_GetPropertyStr(a, os_ns, "setTimeout");
    TASK_CHECK(JS_IsFunction(a, set_to));
    call_args[0] = v3;
    call_args[1] = JS_NewInt32(a, 600000);
    ret = JS_Call(a, set_to, JS_UNDEFINED, 2, call_args);
    TASK_CHECK(!JS_IsException(ret));
    JS_FreeValue(a, ret);
    JS_FreeValue(a, set_to);
    JS_FreeValue(a, os_ns);
    JS_FreeValue(a, v3); /* timer is now the sole holder of v3 */

    /* v5 rooted by A global; v6 rooted by B global. */
    g = JS_GetGlobalObject(a);
    TASK_CHECK(JS_SetPropertyStr(a, g, "__keepA", JS_DupValue(a, v5)) >= 0);
    JS_FreeValue(a, g);
    JS_FreeValue(a, v5);

    g = JS_GetGlobalObject(b);
    TASK_CHECK(JS_SetPropertyStr(b, g, "__keepB", JS_DupValue(b, v6)) >= 0);
    JS_FreeValue(b, g);
    JS_FreeValue(b, v6);

    /* B queue job holding v7; drop the host ref so the queue is the holder. */
    {
        JSValue argv_jb[1] = { v7 };
        TASK_CHECK(JS_EnqueueJob(b, rel_noop_job, 1, argv_jb) == 0);
    }
    JS_FreeValue(b, v7);

    /* ---- close A: must release queue entries and A timer ---- */
    rel_stage = ST_CLOSE;
    js_std_close_context(a);

    for (i = 0; i < 4; i++) {
        TASK_CHECK(rel_slots[i].times == 1);
        TASK_CHECK(rel_slots[i].nev == 1);
        TASK_CHECK(rel_slots[i].stages[0] == ST_CLOSE);
    }
    for (i = 4; i < REL_N; i++)
        TASK_CHECK(rel_slots[i].times == 0);
    TASK_CHECK(rel_job_runs == 0); /* A's queued jobs never executed */

    /* ---- explicit GC changes nothing about the already-released refs ---- */
    rel_stage = ST_GC1;
    JS_RunGC(rt);
    for (i = 0; i < 4; i++) {
        TASK_CHECK(rel_slots[i].times == 1);
        TASK_CHECK(rel_slots[i].nev == 1);
    }
    for (i = 4; i < REL_N; i++)
        TASK_CHECK(rel_slots[i].times == 0);

    /* ---- host releases its own retained value v4 ---- */
    rel_stage = ST_HOSTFREE;
    JS_FreeValue(a, v4);
    TASK_CHECK(rel_slots[4].times == 1);
    TASK_CHECK(rel_slots[4].stages[0] == ST_HOSTFREE);

    /* ---- pump B: its queued job runs and releases v7 ---- */
    rel_stage = ST_PUMPB;
    r = pump_until_idle(b, &ec, 100, 10);
    TASK_CHECK(r == -1 && ec == NULL);
    TASK_CHECK(rel_job_runs == 1); /* only B's job ran */
    TASK_CHECK(rel_slots[7].times == 1);
    TASK_CHECK(rel_slots[7].stages[0] == ST_PUMPB);
    TASK_CHECK(rel_slots[6].times == 0); /* B global still roots v6 */

    /* ---- normal host teardown: release context refs, then explicit GC ----
       JS_FreeContext drops the host's context reference; C functions and
       modules may hold realm references, so the context heap is reclaimed
       by the following JS_RunGC / JS_FreeRuntime sequence (the documented
       embedding order). Tracked objects rooted in context globals therefore
       finalize in the GC/runtime teardown phases, exactly once. */
    rel_stage = ST_FREEA;
    JS_FreeContext(a);

    rel_stage = ST_FREEB;
    JS_FreeContext(b);

    rel_stage = ST_GC2;
    JS_RunGC(rt);
    js_std_free_handlers(rt);

    /* ---- runtime teardown; every tracked object finalized exactly once ---- */
    rel_stage = ST_FREERT;
    JS_FreeRuntime(rt);

    /* Queue/timer/host/pump-owned refs are released at the identified step. */
    for (i = 0; i < 4; i++) {
        TASK_CHECK(rel_slots[i].times == 1);
        TASK_CHECK(rel_slots[i].nev == 1);
        TASK_CHECK(rel_slots[i].stages[0] == expected_stage[i]);
    }
    TASK_CHECK(rel_slots[4].times == 1);
    TASK_CHECK(rel_slots[4].stages[0] == ST_HOSTFREE);
    TASK_CHECK(rel_slots[7].times == 1);
    TASK_CHECK(rel_slots[7].stages[0] == ST_PUMPB);

    /* Global-rooted objects 5 (A) and 6 (B) survive close and the host
       FreeContext calls but are reclaimed by the explicit JS_RunGC in the
       canonical FreeContext -> RunGC -> FreeRuntime sequence, each once. */
    for (i = 5; i <= 6; i++) {
        TASK_CHECK(rel_slots[i].times == 1);
        TASK_CHECK(rel_slots[i].nev == 1);
        TASK_CHECK(rel_slots[i].stages[0] == ST_GC2);
    }
    /* Every object, identified by its own slot/opaque, finalized once and
       the queued/callable references were never invoked. */
    for (i = 0; i < REL_N; i++) {
        TASK_CHECK(rel_slots[i].times == 1);
        TASK_CHECK(rel_slots[i].nev == 1);
        TASK_CHECK(rel_slots[i].calls == 0);
    }
    return 0;
}

/* A close must not finalize objects still rooted by the context global;
   the JS_FreeContext + JS_RunGC + JS_FreeRuntime sequence finalizes each
   per-context tracked object exactly once. */
static int case_release_context_teardown_each_once(void)
{
    JSRuntime *rt = JS_NewRuntime();
    TLog la = { .label = "A" }, lb = { .label = "B" };
    JSContext *a, *b;
    JSValue va, vb, ga, gb;
    RelSlot sa = { .id = 100 }, sb = { .id = 101 };

    TASK_CHECK(rt != NULL);
    js_std_init_handlers(rt);
    TASK_CHECK(JS_NewClassID(rt, &rel_class_id) != 0);
    TASK_CHECK(JS_NewClass(rt, rel_class_id, &rel_class_def) == 0);

    a = mk_ctx(rt, &la);
    b = mk_ctx(rt, &lb);
    TASK_CHECK(a && b);

    rel_stage = ST_SETUP;
    va = JS_NewObjectClass(a, rel_class_id);
    vb = JS_NewObjectClass(b, rel_class_id);
    TASK_CHECK(!JS_IsException(va) && !JS_IsException(vb));
    JS_SetOpaque(va, &sa);
    JS_SetOpaque(vb, &sb);

    ga = JS_GetGlobalObject(a);
    gb = JS_GetGlobalObject(b);
    TASK_CHECK(JS_SetPropertyStr(a, ga, "__trackedA", va) >= 0); /* consumes ref */
    TASK_CHECK(JS_SetPropertyStr(b, gb, "__trackedB", vb) >= 0);
    JS_FreeValue(a, ga);
    JS_FreeValue(b, gb);
    /* JS_SetPropertyStr consumed the passed value, so no extra FreeValue
       of va/vb here: the property owns the single reference. */

    /* Closing A's async lane does not release objects rooted by the
       context global or by host JSValues. */
    rel_stage = ST_CLOSE;
    js_std_close_context(a);
    TASK_CHECK(sa.times == 0);
    TASK_CHECK(sb.times == 0);

    /* Host releases its context references; the canonical
       FreeContext -> RunGC -> FreeRuntime sequence reclaims the heaps. */
    rel_stage = ST_FREEA;
    JS_FreeContext(a);
    rel_stage = ST_FREEB;
    JS_FreeContext(b);

    rel_stage = ST_GC2;
    JS_RunGC(rt);
    js_std_free_handlers(rt);

    rel_stage = ST_FREERT;
    JS_FreeRuntime(rt);

    /* Each per-context tracked object is identified by its own slot and
       finalized exactly once by the explicit GC after the host released
       both context references. */
    TASK_CHECK(sa.times == 1 && sa.nev == 1);
    TASK_CHECK(sb.times == 1 && sb.nev == 1);
    TASK_CHECK(sa.stages[0] == ST_GC2);
    TASK_CHECK(sb.stages[0] == ST_GC2);
    return 0;
}

/* ------------------------------------------------------------------ */
/* task_cases registry consumed by task_support/driver.c (no main)    */
/* ------------------------------------------------------------------ */

const struct task_case task_cases[] = {
    { "jobs",       "interleave_close_before_start",
      case_jobs_interleave_close_before },
    { "jobs",       "engine_lane_close_api",
      case_jobs_engine_lane_api },
    { "jobs",       "cjob_error_attribution",
      case_jobs_cjob_error_attribution },
    { "timers",     "close_removes_timer_lane",
      case_timers_close_removes_lane },
    { "timers",     "timer_error_attribution",
      case_timers_error_attribution },
    { "timers",     "sleep_async_promise_stays_pending",
      case_timers_sleep_promise_pending },
    { "reentrant",  "close_self_from_job",
      case_reentrant_close_self_in_job },
    { "reentrant",  "close_sibling_from_callback",
      case_reentrant_close_sibling },
    { "reentrant",  "close_self_from_timer_callback",
      case_reentrant_close_self_in_timer },
    { "reentrant",  "rejection_tracker_selective_cleanup",
      case_reentrant_rejection_tracker_cleanup },
    { "release",   "queue_timer_refs_finalized_once",
      case_release_queue_and_timer_refs },
    { "release",   "context_teardown_finalizes_each_once",
      case_release_context_teardown_each_once },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

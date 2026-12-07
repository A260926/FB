/*
 * examples/close_preview.c
 *
 * Standalone embedding example for per-preview context shutdown in a
 * single QuickJS-NG runtime. Two real preview contexts (A and B) load the
 * same demo/preview.js module (timer, sleepAsync, Promise microtasks and
 * an interval). The host pumps the shared runtime, closes preview A with
 * js_std_close_context() while B is still running, and checks that:
 *
 *   - B completes its full trace in the original order (phase === 4);
 *   - A's trace stops growing at the close point (its queued jobs,
 *     timers, sleepAsync wait and rejection records are retired);
 *   - the runtime and B keep working; no JS_FreeContext is involved.
 *
 * Build/run via: bash task_support/run.sh target
 * (or the compile line printed by task_support/build.sh).
 */
#include "quickjs.h"
#include "quickjs-libc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <errno.h>

#define DEMO_CHECK(c) do { \
    if (!(c)) { \
        fprintf(stderr, "CONTEXT_CLOSE_DEMO_FAIL %s:%d %s\n", \
                __FILE__, __LINE__, #c); \
        exit(1); \
    } \
} while (0)

typedef struct {
    const char *label;
    char trace[2048];
    int len;
    int closed;
} Preview;

static JSValue demo_emit(JSContext *ctx, JSValueConst self,
                         int argc, JSValueConst *argv)
{
    Preview *p = (Preview *)JS_GetContextOpaque(ctx);
    const char *s;
    int written;
    (void)self;
    DEMO_CHECK(p != NULL && p->label != NULL);
    s = argc > 0 ? JS_ToCString(ctx, argv[0]) : NULL;
    DEMO_CHECK(s != NULL);
    written = snprintf(p->trace + p->len, sizeof(p->trace) - (size_t)p->len,
                       "%s%s", p->len ? "|" : "", s);
    JS_FreeCString(ctx, s);
    DEMO_CHECK(written > 0 && p->len + written < (int)sizeof(p->trace));
    p->len += written;
    return JS_UNDEFINED;
}

static JSContext *make_preview(JSRuntime *rt, Preview *p)
{
    JSContext *ctx = JS_NewContext(rt);
    DEMO_CHECK(ctx != NULL);
    JS_SetContextOpaque(ctx, p);
    DEMO_CHECK(js_init_module_os(ctx, "qjs:os") != NULL);
    JSValue global = JS_GetGlobalObject(ctx);
    DEMO_CHECK(JS_SetPropertyStr(ctx, global, "emit",
                                 JS_NewCFunction(ctx, demo_emit, "emit", 1)) >= 0);
    JS_FreeValue(ctx, global);
    return ctx;
}

static void eval_preview(JSContext *ctx, const char *source, size_t size)
{
    JSValue value = JS_Eval(ctx, source, size, "demo/preview.js",
                            JS_EVAL_TYPE_MODULE);
    if (JS_IsException(value)) {
        js_std_dump_error(ctx);
        exit(2);
    }
    JS_FreeValue(ctx, value);
}

/* One pump step with the attribution-aware entry. Returns the
   js_std_loop_once_ctx result; *error_ctx is set on -2. */
static int pump_step(JSContext *pump, JSContext **error_ctx)
{
    return js_std_loop_once_ctx(pump, error_ctx);
}

static void sleep_capped(int ms)
{
    struct timespec ts;
    if (ms <= 0)
        return;
    if (ms > 10)
        ms = 10; /* the demo timers are 0/1 ms; cap host waits */
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    while (nanosleep(&ts, &ts) && errno == EINTR)
        continue;
}

/* Pump up to max_steps calls until idle (-1). Returns 0 on idle, -2 on
   a callback error (dumped against error_ctx), 1 on step cap. */
static int drive_to_idle(JSContext *pump, int max_steps)
{
    int i;
    for (i = 0; i < max_steps; i++) {
        JSContext *err_ctx = NULL;
        int delay = pump_step(pump, &err_ctx);
        if (delay == -2) {
            fprintf(stderr, "CONTEXT_CLOSE_DEMO loop error owned by ctx %p\n",
                    (void *)err_ctx);
            if (err_ctx != NULL)
                js_std_dump_error(err_ctx);
            return -2;
        }
        if (delay == -1)
            return 0;
        if (delay > 0)
            sleep_capped(delay);
    }
    return 1;
}

/* Run exactly `steps` pump calls (used to reach a mid-flight point). */
static void drive_steps(JSContext *pump, int steps)
{
    int i;
    for (i = 0; i < steps; i++) {
        JSContext *err_ctx = NULL;
        int delay = pump_step(pump, &err_ctx);
        if (delay == -2) {
            fprintf(stderr, "CONTEXT_CLOSE_DEMO mid-run error owned by %p\n",
                    (void *)err_ctx);
            if (err_ctx != NULL)
                js_std_dump_error(err_ctx);
            exit(3);
        }
        if (delay == -1)
            break;
        if (delay > 0)
            sleep_capped(delay);
    }
}

static int read_phase(JSContext *ctx)
{
    JSValue global = JS_GetGlobalObject(ctx);
    JSValue phase_val = JS_GetPropertyStr(ctx, global, "phase");
    int32_t phase = -1;
    if (JS_ToInt32(ctx, &phase, phase_val) != 0)
        phase = -1;
    JS_FreeValue(ctx, phase_val);
    JS_FreeValue(ctx, global);
    return (int)phase;
}

int main(void)
{
    JSRuntime *rt;
    Preview pa = { .label = "A" }, pb = { .label = "B" };
    JSContext *a, *b;
    size_t source_size = 0;
    uint8_t *source;
    int rc;
    int a_len_at_close;

    rt = JS_NewRuntime();
    DEMO_CHECK(rt != NULL);
    js_std_init_handlers(rt);

    a = make_preview(rt, &pa);
    b = make_preview(rt, &pb);

    /* The real script input shared by both preview contexts. */
    source = js_load_file(a, &source_size, "demo/preview.js");
    DEMO_CHECK(source != NULL && source_size > 0);
    eval_preview(a, (const char *)source, source_size);
    eval_preview(b, (const char *)source, source_size);
    js_free(a, source);

    printf("CONTEXT_CLOSE_DEMO loaded demo/preview.js into contexts A and B\n");

    /* Let both previews start: microtask jobs flush on the first pump
       call and the 1 ms timers begin to fire. Stop while work is pending
       so the close genuinely retires live entries. */
    drive_steps(b, 3);
    DEMO_CHECK(strstr(pa.trace, "microtask") != NULL);
    DEMO_CHECK(strstr(pb.trace, "microtask") != NULL);
    printf("CONTEXT_CLOSE_DEMO before close A=%s\n", pa.trace);
    printf("CONTEXT_CLOSE_DEMO before close B=%s\n", pb.trace);

    /* Snapshot A's progress, then close ONLY preview A. This marks A's
       job lane closed, drops its queued jobs and retires its timers /
       sleepAsync wait / rejection records. A is not freed. */
    a_len_at_close = pa.len;
    js_std_close_context(a);
    pa.closed = 1;
    DEMO_CHECK(JS_IsContextJobsClosed(a));
    DEMO_CHECK(!JS_IsContextJobsClosed(b));
    printf("CONTEXT_CLOSE_DEMO js_std_close_context(A) called; A trace frozen at %d bytes\n",
           a_len_at_close);

    /* Keep driving the shared runtime with B as the pump context. The
       attribution rules route B's jobs/timers to B regardless of pump. */
    rc = drive_to_idle(b, 500);
    DEMO_CHECK(rc == 0);
    DEMO_CHECK(!JS_IsJobPending(rt));

    printf("CONTEXT_CLOSE_DEMO after run A=%s\n", pa.trace);
    printf("CONTEXT_CLOSE_DEMO after run B=%s phase=%d\n", pb.trace, read_phase(b));

    /* B must have run the genuine preview to completion in order. */
    DEMO_CHECK(!strncmp(pb.trace, "microtask|", 10));
    DEMO_CHECK(strstr(pb.trace, "sleep") != NULL);
    DEMO_CHECK(strstr(pb.trace, "timeout") != NULL);
    DEMO_CHECK(strstr(pb.trace, "interval1|interval2") != NULL);
    DEMO_CHECK(read_phase(b) == 4);

    /* Closed A must not have produced any action after the close point. */
    DEMO_CHECK(pa.len == a_len_at_close);
    DEMO_CHECK(JS_IsContextJobsClosed(a));
    DEMO_CHECK(!JS_IsContextJobsClosed(b));

    /* The runtime and sibling context are still healthy. */
    {
        JSValue probe = JS_Eval(b, "1 + 1", 5, "close-preview-probe.js",
                               JS_EVAL_TYPE_GLOBAL);
        int32_t two = 0;
        DEMO_CHECK(!JS_IsException(probe));
        DEMO_CHECK(JS_ToInt32(b, &two, probe) == 0 && two == 2);
        JS_FreeValue(b, probe);
    }

    /* Host reference/ownership teardown: the libc handler state is torn
       down first (it owns the timer/rejection lists), then the contexts
       the host created are freed, GC runs and the runtime is freed. */
    js_std_free_handlers(rt);
    JS_FreeContext(a);
    JS_FreeContext(b);
    JS_RunGC(rt);
    JS_FreeRuntime(rt);

    puts("CONTEXT_CLOSE_DEMO_OK");
    return 0;
}
